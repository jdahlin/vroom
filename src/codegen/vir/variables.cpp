/* The walker's registers across blocks.  A variable is a value per block; a read in a block that
   has not written it is a load from a slot of its own, and after the walk the nearest writing
   predecessors store into that slot.  `promote` makes the slots SSA again. */
#include <algorithm>
#include "vir/edit.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "common/vector.h"
#include "builder.h"
#include "common/span.h"
namespace codegen
{

/* ---------------- variables ---------------- */

static uint64_t virbuild_variable_key(uint32_t b, uint32_t var)
{
    return static_cast<uint64_t>(b) << 32 | var;
}

/* every entry of the table empty */
VPRIV void virbuild_variable_table_clear(VirbuildContext *context)
{
    if (!++context->variable_generation) { /* (the generations wrapped) */
        if (context->variable_entry_allocated)
            memset(context->variable_entries, 0,
                   context->variable_entry_allocated *
                       sizeof *context->variable_entries);
        context->variable_generation = 1;
    }
}

VPRIV uint32_t *virbuild_variable_slot(CodegenContext *e, uint32_t b,
                                       uint32_t var, bool add)
{
    VirbuildContext *context = e->vir_builder;
    uint64_t key = virbuild_variable_key(b, var) + 1;

    if (add && (context->variable_entry_count + 1) * 2 >
                   context->variable_entry_capacity) {
        /* the next size, inside the allocation when a larger function left one: the table a
		 * function probes is as large as it needs, not as the largest one seen needed */
        uint32_t oc = context->variable_entry_capacity, nc = oc * 2, n = 0;
        if (!oc)
            nc = VIRBUILD_VARIABLE_TABLE_INITIAL;
        auto *live = static_cast<VirbuildVariableEntry *>(
            malloc((static_cast<size_t>(context->variable_entry_count) + 1) *
                   sizeof(VirbuildVariableEntry)));

        if (!live)
            virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));
        for (const auto &variable_entry :
             common::vspan(context->variable_entries, oc))
            if (variable_entry.generation == context->variable_generation)
                live[n++] = variable_entry;
        if (nc > context->variable_entry_allocated) {
            free(context->variable_entries);
            context->variable_entries = static_cast<VirbuildVariableEntry *>(
                calloc(nc, sizeof *context->variable_entries));
            if (!context->variable_entries) {
                context->variable_entry_capacity =
                    context->variable_entry_allocated = 0;
                free(live);
                virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));
            }
            context->variable_entry_allocated = nc;
            context->variable_generation = 1;
        } else {
            virbuild_variable_table_clear(context);
        }
        context->variable_entry_capacity = nc;
        for (const auto &entry : common::vspan(live, n)) {
            uint32_t j =
                static_cast<uint32_t>(entry.key * 0x9e3779b97f4a7c15ull >> 40) &
                (nc - 1);

            while (context->variable_entries[j].generation ==
                   context->variable_generation)
                j = (j + 1) & (nc - 1);
            context->variable_entries[j] = entry;
            context->variable_entries[j].generation =
                context->variable_generation;
        }
        free(live);
    }
    if (!context->variable_entry_capacity)
        return nullptr;
    for (uint32_t j = static_cast<uint32_t>(key * 0x9e3779b97f4a7c15ull >> 40) &
                      (context->variable_entry_capacity - 1);
         ; j = (j + 1) & (context->variable_entry_capacity - 1)) {
        if (context->variable_entries[j].generation !=
            context->variable_generation) {
            if (!add)
                return nullptr;
            context->variable_entries[j].key = key;
            context->variable_entries[j].generation =
                context->variable_generation;
            context->variable_entry_count++;
            return &context->variable_entries[j].value;
        }
        if (context->variable_entries[j].key == key)
            return &context->variable_entries[j].value;
    }
}

VPRIV void virbuild_variable_write(CodegenContext *e, uint32_t var, uint32_t b,
                                   uint32_t v)
{
    /* (the block writes a variable: not empty, whatever its instructions) */
    e->vir_builder->f.blocks[b].pad |= VIRBUILD_BLOCK_WRITES;
    *virbuild_variable_slot(e, b, var, true) = v;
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

    return v;
}

VPRIV void virbuild_slot_store(CodegenContext *e, uint32_t b, uint32_t slot,
                               uint32_t v)
{
    uint32_t flags = virbuild_slot_access(e->vir_builder->f.insns[v].type);
    uint32_t a = virbuild_constant_make(e, vir::Op::Slotaddr, vir::Type::Ptr,
                                        slot, 0, 0);
    virbuild_block_insn_append(e, b, vir::Op::Store, vir::Type::Void, flags, a,
                               v, 0);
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
    VirbuildContext *context = e->vir_builder;
    uint32_t *d = virbuild_variable_slot(e, b, var, false);

    if (d)
        return *d;
    vir::Type type = virbuild_join_type(ty);
    uint32_t bytes = virbuild_type_bytes(type);
    uint32_t slot = virbuild_slot_private(e, bytes);
    uint32_t v = virbuild_slot_load(e, b, slot, type);

    context->joins = static_cast<VirbuildJoin *>(common::vector_reserve(
        context->joins, &context->join_capacity, context->join_count + 1,
        sizeof *context->joins));
    context->joins[context->join_count++] = {
        .block = b, .var = var, .slot = slot, .type = type};
    virbuild_variable_write(e, var, b, v);
    return v;
}

/* each join's slot is stored at the end of the writing blocks that reach it first: what is to
   be stored, by block (the predecessors are vir::dominators_build's) */
static void virbuild_joins_find(CodegenContext *e)
{
    VirbuildContext *context = e->vir_builder;
    const vir::Function *f = &context->f;
    size_t blocks = f->block_count;
    /* per block: the join (+1) that last visited it; and the blocks left to visit */
    auto *visited =
        static_cast<uint32_t *>(virbuild_pass_scratch_get(e, 8 * blocks));
    uint32_t *work = visited + blocks;

    memset(visited, 0, 4 * blocks);
    context->store_count = 0;
    for (uint32_t i = 0; i < context->join_count; i++) {
        VirbuildJoin join = context->joins[i];
        uint32_t n = 0, b = join.block;

        for (;;) {
            const vir::Block &k = f->blocks[b];

            for (uint32_t j = 0; j < k.predecessor_count; j++) {
                uint32_t q = f->extra[k.predecessor_first + j];

                if (visited[q] != i + 1) {
                    visited[q] = i + 1;
                    work[n++] = q;
                }
            }
            /* store in the blocks that write var; go on up from one that does not */
            b = VIRBUILD_BLOCK_NONE;
            while (n && b == VIRBUILD_BLOCK_NONE) {
                uint32_t q = work[--n];
                const uint32_t *d =
                    virbuild_variable_slot(e, q, join.var, false);

                if (!d) {
                    b = q;
                    continue;
                }
                context->stores =
                    static_cast<VirbuildStore *>(common::vector_reserve(
                        context->stores, &context->store_capacity,
                        context->store_count + 1, sizeof *context->stores));
                context->stores[context->store_count++] = {.block = q,
                                                           .value = *d,
                                                           .slot = join.slot,
                                                           .type = join.type};
            }
            if (b == VIRBUILD_BLOCK_NONE)
                break;
        }
    }
}

/* the joins' stores, each block that takes some rebuilt with them before its branch (the
   `canon` row puts the function in canonical form) */
VPRIV bool virbuild_joins_store(CodegenContext *e)
{
    VirbuildContext *context = e->vir_builder;
    vir::Function *f = &context->f;

    virbuild_joins_find(e);
    if (!context->store_count)
        return true;
    std::sort(context->stores, context->stores + context->store_count,
              [](const VirbuildStore &x, const VirbuildStore &y) {
                  if (x.block != y.block)
                      return x.block < y.block;
                  return x.slot < y.slot;
              });
    vir::Editor editor(f);

    context->editor = &editor;
    for (uint32_t i = 0; i < context->store_count;) {
        uint32_t q = context->stores[i].block;
        uint32_t first = f->blocks[q].first,
                 last = first + f->blocks[q].insn_count - 1;

        editor.block_restart(q);
        for (uint32_t v = first; v < last; v++)
            if (!vir::opcode_is_constant(f->insns[v].op))
                editor.copy(v);
        context->edit_at = last;
        for (; i < context->store_count && context->stores[i].block == q; i++) {
            const VirbuildStore &s = context->stores[i];

            virbuild_slot_store(
                e, q, s.slot,
                virbuild_value_convert_in_block(e, q, s.value, s.type));
        }
        editor.copy(last);
    }
    context->editor = nullptr;
    /* (only finish moves the debug values with the instructions) */
    if (f->debug_value_count)
        return editor.finish();
    return editor.rename();
}
} // namespace codegen
