/*
 * statement.c: the walker's statements: the per-function state (wkst), initializers, declarations,
 * switch, control flow, inlining, and the function itself (walk_function_emit).
 *
 * Every function is a template over its target (expression.cpp has the rules that follow).  walk_function_emit(e, s) is what tu.c (for
 * x86-64) and codegen/vir/build-attempt.cpp call for one function; it sets up the frame slots and labels (all
 * indexed per symbol or node with a generation number, so nothing is cleared between functions),
 * walks the body, and finishes through WALK_LOWER(finish).  Reachability (e->reach) follows branches so that
 * no code is generated behind constant conditions; array-element constants are forgotten at every
 * label (walk_label_place), so no fact crosses a join.  Inlining is done here: an inlined copy binds its
 * parameters to the arguments, and its returns go to a label (wkinl); the prepass (prepass.c) says
 * whether a function may be inlined.
 */
module;

#include "port/jump.h"
#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/literal.h"

module codegen;

import :internal;
import :walk;

extern "C++" {
#include "templates.h"

namespace codegen
{

/* ---------------- state ---------------- */

template <class Target>
void walk_label_place_t(CodegenContext *e, uint32_t label)
{
    Target::op_label(e, label);
}

template <class Target> WalkState *walk_state_get_t(CodegenContext *e)
{
    cc::Unit *c = e->compile_context;
    WalkState *state = e->walk_state;

    if (!state) {
        state = static_cast<WalkState *>(calloc(1, sizeof *state));
        if (!state)
            common::out_of_memory();
        state->cases = static_cast<WalkCase *>(
            codegen_memory_reserve(WALK_CASE_MAX * sizeof(WalkCase)));
        e->walk_state = state;
    }
    if (!state->symbol_generations) {
        /* sized for this TU (gen-tagged: never cleared); one TU per ecx */
        state->symbol_generations =
            static_cast<uint32_t *>(codegen_memory_reserve(
                (static_cast<size_t>(codegen_symbol_count(c)) + 64) *
                sizeof(uint32_t)));
        state->symbol_freed_generations =
            static_cast<uint32_t *>(codegen_memory_reserve(
                (static_cast<size_t>(codegen_symbol_count(c)) + 64) *
                sizeof(uint32_t)));
        state->symbol_offsets = static_cast<int64_t *>(codegen_memory_reserve(
            (static_cast<size_t>(codegen_symbol_count(c)) + 64) *
            sizeof(int64_t)));
        state->label_generations =
            static_cast<uint32_t *>(codegen_memory_reserve(
                (static_cast<size_t>(codegen_label_count(c)) + 64) *
                sizeof(uint32_t)));
        state->user_labels = static_cast<uint32_t *>(codegen_memory_reserve(
            (static_cast<size_t>(codegen_label_count(c)) + 64) *
            sizeof(uint32_t)));
        state->case_generations =
            static_cast<uint32_t *>(codegen_memory_reserve(
                (static_cast<size_t>(c->nnode) + 64) * sizeof(uint32_t)));
        state->case_labels = static_cast<uint32_t *>(codegen_memory_reserve(
            (static_cast<size_t>(c->nnode) + 64) * sizeof(uint32_t)));
        state->constant_generations =
            static_cast<uint32_t *>(codegen_memory_reserve(
                (static_cast<size_t>(codegen_symbol_count(c)) + 64) *
                sizeof(uint32_t)));
        state->constant_values =
            static_cast<CodegenValue *>(codegen_memory_reserve(
                (static_cast<size_t>(codegen_symbol_count(c)) + 64) *
                sizeof(CodegenValue)));
        state->constant_p_generations =
            static_cast<uint32_t *>(codegen_memory_reserve(
                (static_cast<size_t>(codegen_symbol_count(c)) + 64) *
                sizeof(uint32_t)));
        state->label_instances = static_cast<uint32_t *>(codegen_memory_reserve(
            (static_cast<size_t>(codegen_label_count(c)) + 64) *
            sizeof(uint32_t)));
        state->case_instances = static_cast<uint32_t *>(codegen_memory_reserve(
            (static_cast<size_t>(c->nnode) + 64) * sizeof(uint32_t)));
        state->cleanup_symbol_nodes =
            static_cast<uint32_t *>(codegen_memory_reserve(
                (static_cast<size_t>(codegen_symbol_count(c)) + 64) *
                sizeof(uint32_t)));
        state->cleanup_symbol_generations =
            static_cast<uint32_t *>(codegen_memory_reserve(
                (static_cast<size_t>(codegen_symbol_count(c)) + 64) *
                sizeof(uint32_t)));
        state->label_cleanup_nodes =
            static_cast<uint32_t *>(codegen_memory_reserve(
                (static_cast<size_t>(codegen_label_count(c)) + 64) *
                sizeof(uint32_t)));
        state->label_cleanup_generations =
            static_cast<uint32_t *>(codegen_memory_reserve(
                (static_cast<size_t>(codegen_label_count(c)) + 64) *
                sizeof(uint32_t)));
        state->vla_zero_generations =
            static_cast<uint32_t *>(codegen_memory_reserve(
                (static_cast<size_t>(codegen_symbol_count(c)) + 64) *
                sizeof(uint32_t)));
        state->vla_generations = static_cast<uint32_t *>(codegen_memory_reserve(
            (static_cast<size_t>(c->nnode) + 64) * sizeof(uint32_t)));
        state->vla_instances = static_cast<uint32_t *>(codegen_memory_reserve(
            (static_cast<size_t>(c->nnode) + 64) * sizeof(uint32_t)));
        state->vla_offsets = static_cast<int64_t *>(codegen_memory_reserve(
            (static_cast<size_t>(c->nnode) + 64) * sizeof(int64_t)));
    }
    return state;
}

/* the walker's and the lowering's state of this ecx, given back (the TU is done) */
template <class Target> static void walk_context_free_t(CodegenContext *e)
{
    cc::Unit *c = e->compile_context;
    WalkState *state = e->walk_state;

    Target::op_ecx_free(e);
    if (!state)
        return;
    if (state->symbol_generations) {
        port::memory_unmap(state->symbol_generations,
                           (static_cast<size_t>(codegen_symbol_count(c)) + 64) *
                               sizeof(uint32_t));
        port::memory_unmap(state->symbol_freed_generations,
                           (static_cast<size_t>(codegen_symbol_count(c)) + 64) *
                               sizeof(uint32_t));
        port::memory_unmap(state->symbol_offsets,
                           (static_cast<size_t>(codegen_symbol_count(c)) + 64) *
                               sizeof(int64_t));
        port::memory_unmap(state->label_generations,
                           (static_cast<size_t>(codegen_label_count(c)) + 64) *
                               sizeof(uint32_t));
        port::memory_unmap(state->user_labels,
                           (static_cast<size_t>(codegen_label_count(c)) + 64) *
                               sizeof(uint32_t));
        port::memory_unmap(state->case_generations,
                           (static_cast<size_t>(c->nnode) + 64) *
                               sizeof(uint32_t));
        port::memory_unmap(state->case_labels,
                           (static_cast<size_t>(c->nnode) + 64) *
                               sizeof(uint32_t));
        port::memory_unmap(state->constant_generations,
                           (static_cast<size_t>(codegen_symbol_count(c)) + 64) *
                               sizeof(uint32_t));
        port::memory_unmap(state->constant_values,
                           (static_cast<size_t>(codegen_symbol_count(c)) + 64) *
                               sizeof(CodegenValue));
        port::memory_unmap(state->constant_p_generations,
                           (static_cast<size_t>(codegen_symbol_count(c)) + 64) *
                               sizeof(uint32_t));
        port::memory_unmap(state->label_instances,
                           (static_cast<size_t>(codegen_label_count(c)) + 64) *
                               sizeof(uint32_t));
        port::memory_unmap(state->case_instances,
                           (static_cast<size_t>(c->nnode) + 64) *
                               sizeof(uint32_t));
        port::memory_unmap(state->cleanup_symbol_nodes,
                           (static_cast<size_t>(codegen_symbol_count(c)) + 64) *
                               sizeof(uint32_t));
        port::memory_unmap(state->cleanup_symbol_generations,
                           (static_cast<size_t>(codegen_symbol_count(c)) + 64) *
                               sizeof(uint32_t));
        port::memory_unmap(state->label_cleanup_nodes,
                           (static_cast<size_t>(codegen_label_count(c)) + 64) *
                               sizeof(uint32_t));
        port::memory_unmap(state->label_cleanup_generations,
                           (static_cast<size_t>(codegen_label_count(c)) + 64) *
                               sizeof(uint32_t));
        port::memory_unmap(state->vla_zero_generations,
                           (static_cast<size_t>(codegen_symbol_count(c)) + 64) *
                               sizeof(uint32_t));
        port::memory_unmap(state->vla_generations,
                           (static_cast<size_t>(c->nnode) + 64) *
                               sizeof(uint32_t));
        port::memory_unmap(state->vla_instances,
                           (static_cast<size_t>(c->nnode) + 64) *
                               sizeof(uint32_t));
        port::memory_unmap(state->vla_offsets,
                           (static_cast<size_t>(c->nnode) + 64) *
                               sizeof(int64_t));
    }
    port::memory_unmap(state->cases, WALK_CASE_MAX * sizeof(WalkCase));
    state->cleanups.release();
    state->cleanup_nodes.release();
    state->eh_lsda.release();
    free(state);
    e->walk_state = nullptr;
}

/* a temporary frame slot: from the free ranges when one fits, else new */
template <class Target>
int64_t walk_slot_temporary_t(CodegenContext *e, uint64_t size, uint32_t align)
{
    WalkState *state = e->walk_state;
    int64_t o = 0;

    if (!state->statement_depth || size > UINT32_MAX)
        return walk_slot_permanent_t<Target>(e, size, align);
    align = std::max<uint32_t>(align, 1);
    if (codegen::walk_slot_free_take(state, size, align, &o))
        Target::op_slot(e, o, size, align, WalkSlotTemporary);
    else
        o = walk_slot_permanent_kind_t<Target>(e, size, align,
                                               WalkSlotTemporary);
    if (state->temporary_slot_in_use_count < WALK_TEMPORARY_SLOT_MAX)
        state->temporary_slots_in_use[state->temporary_slot_in_use_count++] =
            VCC_LITERAL(struct WalkTemporarySlot, o, (uint32_t)size, align);
    return o;
}

/* a frame slot of size bytes for the whole function: its offset from the frame base (negative) */
template <class Target>
int64_t walk_slot_permanent_t(CodegenContext *e, uint64_t size, uint32_t align)
{
    return walk_slot_permanent_kind_t<Target>(e, size, align, WalkSlotFunction);
}

template <class Target>
int64_t walk_slot_permanent_kind_t(CodegenContext *e, uint64_t size,
                                   uint32_t align, int kind)
{
    WalkState *state = e->walk_state;
    int64_t o = 0;

    align = std::max<uint32_t>(align, 1);
    /* Reserve alignment rounding and the prologue's final 16-byte rounding
	   before adding, so even malformed enormous objects cannot overflow. */
    uint64_t limit = static_cast<uint64_t>(INT64_MAX) - align - 15;
    if (static_cast<uint64_t>(state->frame_offset) > limit ||
        size > limit - static_cast<uint64_t>(state->frame_offset))
        codegen_fatal_report(e, e->current_location, "x86-64: frame too large");
    o = state->frame_offset + static_cast<int64_t>(size);
    o = common::align_up_power(o, align);
    state->frame_offset = o;
    common::keep_max(state->frame_alignment, align);
    Target::op_slot(e, -o, size, align, kind);
    return -o;
}

template <class Target> uint32_t walk_label_new_t(CodegenContext *e)
{
    return ++e->walk_state->label_count;
}

/* the label at `i` of a table the walker keeps across functions: a new one the first time this
   function (generation) and this inlined instance asks for it */
template <class Target>
static uint32_t walk_label_slot_get_t(CodegenContext *e, uint32_t *generations,
                                      uint32_t *instances, uint32_t *labels,
                                      uint32_t i)
{
    WalkState *state = e->walk_state;

    if (generations[i] != state->generation ||
        instances[i] != state->instance) {
        generations[i] = state->generation;
        instances[i] = state->instance;
        labels[i] = walk_label_new_t<Target>(e);
    }
    return labels[i];
}

template <class Target>
static uint32_t walk_user_label_find_t(CodegenContext *e, uint32_t l)
{
    WalkState *state = e->walk_state;

    return walk_label_slot_get_t<Target>(e, state->label_generations,
                                         state->label_instances,
                                         state->user_labels, l);
}

template <class Target>
static uint32_t walk_case_label_get_t(CodegenContext *e, uint32_t n)
{
    WalkState *state = e->walk_state;

    return walk_label_slot_get_t<Target>(e, state->case_generations,
                                         state->case_instances,
                                         state->case_labels, n);
}

/* ---------------- initializers ---------------- */

template <class Target>
static bool walk_initializer_is_zero_t(cc::Unit *c, uint32_t v)
{
    const cc::Node *x = ast_node(c, v);

    if (!v || x->op == cc::AstNodeKind::Zero)
        return true;
    if (x->op == cc::AstNodeKind::Number)
        return c->ipool[x->a] == 0;
    if (x->op == cc::AstNodeKind::Cast &&
        (x->cast_kind() == cc::AstCastKind::Integer ||
         x->cast_kind() == cc::AstCastKind::Nop ||
         x->cast_kind() == cc::AstCastKind::NullPointer ||
         x->cast_kind() == cc::AstCastKind::IntegerToPointer))
        return x->cast_kind() == cc::AstCastKind::NullPointer ||
               walk_initializer_is_zero_t<Target>(c, x->a);
    return false;
}

/* the address of d (a frame slot or a symbol) in a new temporary */
template <class Target>
static int walk_lvalue_address_get_t(CodegenContext *e, const CodegenLvalue *d)
{
    if (d->kind == CodegenLvalueRegister)
        codegen_fatal_report(
            e, e->current_location,
            "internal error: an initializer through a register");
    return Target::op_laddr(e, d);
}

/* the elements of init stored into the (already zeroed) object at d; written_whole: volatile stores of
   the whole object follow, so that of a volatile member is none here */
template <class Target>
static void walk_initializer_elements_store_t(CodegenContext *e,
                                              const CodegenLvalue *d,
                                              cc::AstQualifiedType ty,
                                              uint32_t init, bool written_whole)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, init);
    const bool is_volatile = !written_whole && (cc::ast_type_qualifiers(ty) &
                                                cc::AstQualifierVolatile) != 0;

    if (!init || x->op == cc::AstNodeKind::Zero)
        return;
    if (x->op == cc::AstNodeKind::Initializer) {
        const uint32_t *v = &c->lists[x->b];

        if (x->aux == 1) {
            cc::AstQualifiedType et = ast_type(c, ty)->base;
            uint64_t es = codegen_type_size(c, et);

            for (uint32_t i = 0; i < x->c; i++) {
                uint32_t lo = v[3 * i], hi = v[3 * i + 1], vi = v[3 * i + 2];

                for (uint64_t k = lo; k <= hi; k++) {
                    CodegenLvalue el = *d;

                    if (codegen_type_is_bool_vector(c, ty)) {
                        el.offset += static_cast<int64_t>(k / 8);
                        el.is_bitfield = 1, el.width = 1, el.bit_offset = k % 8;
                        walk_bitfield_initialize_t<Target>(e, &el, et, vi,
                                                           is_volatile);
                        continue;
                    }
                    codegen_lvalue_advance(&el, k * es);
                    walk_initializer_elements_store_t<Target>(e, &el, et, vi,
                                                              written_whole);
                }
            }
            return;
        }
        {
            const cc::Tag *r = &c->types.tags[ast_type(c, ty)->aux];

            for (uint32_t i = 0; i < x->c && i < r->nfield; i++) {
                const cc::Field *f = &r->f[i];
                CodegenLvalue el = *d;

                if ((x->aux == 2 && i != x->a) || !v[i])
                    continue;
                codegen_lvalue_advance(&el, f->off / 8);
                if (f->bitfield) {
                    if (walk_initializer_is_zero_t<Target>(c, v[i]))
                        continue;
                    el.is_bitfield = 1;
                    el.bit_offset = static_cast<uint16_t>(f->off % 8);
                    el.width = f->width;
                    el.is_signed = codegen_type_is_signed(c, f->ty);
                    el.record_offset = d->offset;
                    el.record_size = r->size;
                    walk_bitfield_initialize_t<Target>(
                        e, &el, f->ty, v[i],
                        !written_whole && (cc::ast_type_qualifiers(f->ty) &
                                           cc::AstQualifierVolatile) != 0);
                    continue;
                }
                walk_initializer_elements_store_t<Target>(e, &el, f->ty, v[i],
                                                          written_whole);
            }
        }
        return;
    }
    if (x->op == cc::AstNodeKind::String && codegen_type_is_array(c, ty)) {
        /* the literal's bytes (up to the array's size; the rest is zero) */
        const cc::Cstr *s = &c->strs[x->a];
        uint64_t n = static_cast<uint64_t>(s->n) * s->esz,
                 cap = codegen_type_size(c, ty);
        CodegenLvalue src = {.kind = CodegenLvalueSymbol,
                             .align = s->esz,
                             .reference =
                                 reference_make(CodegenReferenceString, x->a)};
        int rd = 0, rs = 0;

        common::keep_min(n, cap);
        codegen_reference_note(e, src.reference);
        rd = walk_lvalue_address_get_t<Target>(e, d);
        rs = Target::op_laddr(e, &src);
        Target::op_copy(e, rd, rs, n);
        Target::op_tfree(e, rs);
        Target::op_tfree(e, rd);
        return;
    }
    if (walk_initializer_is_zero_t<Target>(c, init) &&
        !walk_type_is_in_memory_t<Target>(e, ty))
        return;
    if (walk_type_is_in_memory_t<Target>(e, ty)) {
        /* another object's bytes (a struct variable, a call's result ...) */
        CodegenValue v = walk_value_emit_t<Target>(e, init);
        int rs = walk_value_to_register_t<Target>(e, &v),
            rd = walk_lvalue_address_get_t<Target>(e, d);

        uint64_t bytes = codegen_type_size(c, ty);
        if (codegen_type_is_record(c, ty) &&
            (ast_type(c, ty)->flags & cc::AstTypeFlagAtomic)) {
            /* Initialization is not a concurrent store; copy only the source
			   payload and initialize any padding added by _Atomic. */
            Target::op_zero(e, rd, bytes);
            bytes = codegen_type_size(
                c, cc::ast_qualified_type(ast_type(c, ty)->n, 0));
        }
        if (codegen_type_is_vector(c, ty))
            codegen_copied_vector_set(e, ty, v.align_log2, d->align);
        WalkVolatileCopy access(e, walk_volatile_object(c, init), is_volatile);
        Target::op_copy(e, rd, rs, bytes);
        e->copied_vector = 0;
        Target::op_tfree(e, rs);
        Target::op_tfree(e, rd);
        return;
    }
    {
        CodegenValue v = walk_value_emit_t<Target>(e, init);
        int r = walk_value_to_register_t<Target>(e, &v);

        e->volatile_untag_depth += is_volatile;
        Target::op_store(e, r, d, walk_type_size_t<Target>(c, ty));
        e->volatile_untag_depth -= is_volatile;
        Target::op_tfree(e, r);
    }
}

template <class Target>
void walk_initializer_emit_t(CodegenContext *e, const CodegenLvalue *d,
                             cc::AstQualifiedType t, uint32_t init)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, init);
    cc::AstQualifiedType element = t;

    if (!init)
        return;
    while (codegen_type_is_array(c, element)) /* (the element's qualifiers) */
        element = ast_type(c, element)->base;
    const bool is_volatile =
        (cc::ast_type_qualifiers(element) & cc::AstQualifierVolatile) != 0;
    if (x->op == cc::AstNodeKind::Initializer ||
        x->op == cc::AstNodeKind::Zero ||
        (x->op == cc::AstNodeKind::String && codegen_type_is_array(c, t)) ||
        walk_type_is_in_memory_t<Target>(e, t)) {
        int rd = walk_lvalue_address_get_t<Target>(e, d);

        if (x->op == cc::AstNodeKind::Initializer ||
            x->op == cc::AstNodeKind::Zero || x->op == cc::AstNodeKind::String)
            Target::op_zero(e, rd, codegen_type_size(c, t));
        walk_initializer_elements_store_t<Target>(e, d, t, init, is_volatile);
        if (is_volatile && e->unit->options->opt) {
            /* a volatile object is written by volatile stores, once: over what was made of
               it, whose stores and zeros may go (at -O0 none does) */
            int from = walk_lvalue_address_get_t<Target>(e, d);
            WalkVolatileCopy target(e, false, true);
            Target::op_copy(e, rd, from, codegen_type_size(c, t));
            Target::op_tfree(e, from);
        }
        Target::op_tfree(e, rd);
        return;
    }
    {
        /* a scalar: stored whatever its value (the object was not zeroed) */
        CodegenValue v = walk_value_emit_t<Target>(e, init);
        int r = walk_value_to_register_t<Target>(e, &v);

        e->volatile_untag_depth += is_volatile;
        Target::op_store(e, r, d, walk_type_size_t<Target>(c, t));
        e->volatile_untag_depth -= is_volatile;
        Target::op_tfree(e, r);
    }
}

/* ---------------- declarations ---------------- */

/* fn(v) of a function taking one pointer, v the 8 bytes in frame slot `slot` (a cleanup, _Unwind_Resume) */
template <class Target>
static void walk_call_slot_argument_t(CodegenContext *e, uint32_t fn,
                                      int64_t slot)
{
    cc::Unit *c = e->compile_context;
    WalkArgument a{};
    CodegenValue r{};

    em_abi(e, c->syms[fn].ty);
    Target::op_classify(e, e->compile_context->t_size, &a, false);
    a.slot = slot;
    codegen_reference_note(e, reference_make(CodegenReferenceSymbol, fn));
    e->has_calls = true;
    em_abi(e, c->syms[fn].ty);
    r = Target::op_call(e, reference_make(CodegenReferenceSymbol, fn), nullptr,
                        &a, 1, false, nullptr,
                        codegen_type_primitive(cc::AstTypeKind::Void));
    walk_value_free_t<Target>(e, &r);
}

/* cleanup(f) variable s: f(&s) */
template <class Target>
static void walk_cleanup_call_t(CodegenContext *e, uint32_t s)
{
    cc::Unit *c = e->compile_context;
    uint32_t fn = 0;

    if (codegen_symbol_attributes(c, s)->catch_count)
        return; /* (a catch scope: nothing to run when its block is left) */
    fn = codegen_symbol_canonical(c, codegen_symbol_attributes(c, s)->cleanup);
    CodegenLvalue l = {.kind = CodegenLvalueFrame,
                       .align = 8,
                       .offset = walk_local_slot_t<Target>(e, s)};
    int64_t slot = walk_slot_temporary_t<Target>(e, 8, 8);
    int ra = Target::op_laddr(e, &l);
    CodegenLvalue d = {.kind = CodegenLvalueFrame, .align = 8, .offset = slot};

    Target::op_store(e, ra, &d, 8);
    Target::op_tfree(e, ra);
    walk_call_slot_argument_t<Target>(e, fn, slot);
}

/* cleanup(f) variables: f(&var), innermost first, down to depth `to` (the stack stays) */
template <class Target> void walk_cleanups_run_t(CodegenContext *e, uint32_t to)
{
    WalkState *state = e->walk_state;

    for (uint32_t i = state->cleanups.size(); i-- > to;) {
        uint32_t old = state->eh_cleanup_limit;

        state->eh_cleanup_limit = i;
        walk_cleanup_call_t<Target>(e, state->cleanups[i]);
        state->eh_cleanup_limit = old;
    }
}

/* exceptions: what a call made now unwinds into: 0 nothing (no cleanup live; _Unwind_Resume in a
   pad), UINT32_MAX the terminate pad (a cleanup's call in a landing pad), else the node of the
   innermost live cleanup (a cleanup running on the normal path covers only the ones below it) */
template <class Target> static uint32_t walk_eh_call_node_t(CodegenContext *e)
{
    WalkState *state = e->walk_state;
    uint32_t live = state->cleanups.size();

    if (!state->eh_fn)
        return 0;
    if (state->eh_in_pads == 2)
        return UINT32_MAX;
    if (state->eh_in_pads)
        return 0;
    common::keep_min(live, state->eh_cleanup_limit);
    if (!live)
        return 0;
    return state->cleanup_symbol_nodes[state->cleanups[live - 1]];
}

/* a node of the cleanup scopes' tree: cleanup variable s inside node `parent` */
template <class Target>
static void walk_cleanup_node_add_t(CodegenContext *e, uint32_t s,
                                    uint32_t parent)
{
    WalkState *state = e->walk_state;

    state->cleanup_nodes.push_back({.symbol = s, .parent = parent});
    state->cleanup_symbol_nodes[s] = state->cleanup_nodes.size();
    state->cleanup_symbol_generations[s] = state->generation;
}

/* -g: local s of the function itself folds to the constant value */
template <class Target>
static void walk_debug_constant_t(CodegenContext *e, uint32_t s, int64_t value)
{
    cc::Unit *c = e->compile_context;

    if (!e->walk_state->inline_local_depth &&
        codegen_type_size(c, c->syms[s].ty) <= 8)
        codegen::debug_local_constant(e, s, value,
                                      codegen_type_size(c, c->syms[s].ty) > 4);
}

template <class Target>
static void walk_declaration_emit_t(CodegenContext *e, const cc::Node *x)
{
    cc::Unit *c = e->compile_context;
    uint32_t s = x->a;
    const cc::Sym *y = &c->syms[s];

    walk_array_elements_clear_t<Target>(e, s);

    if (!x->aux && codegen_type_is_variably_modified(c, y->ty)) [[unlikely]]
        walk_vla_sizes_evaluate_t<Target>(e, y->ty, false);
    if (y->kind != cc::AstSymbolKind::Variable ||
        y->sc == cc::AstStorageClass::Static ||
        y->sc == cc::AstStorageClass::Extern ||
        y->sc == cc::AstStorageClass::Typedef)
        return;
    if (ast_type(c, y->ty)->flags & cc::AstTypeFlagVla) {
        walk_vla_declare_t<Target>(e, s, x->b != 0);
        return;
    }
    {
        uint32_t selected = 0;
        if (e->walk_state->inline_call) {
            selected = e->walk_state->inline_call->function;
        } else {
            selected = e->walk_state->function_symbol;
        }
        unsigned recipe = em_unused_init(e, x, selected, 64);

        if (recipe != EmUnusedKeep) {
            if (recipe == EmUnusedEval) {
                CodegenValue v = walk_value_emit_t<Target>(e, x->b);

                walk_value_free_t<Target>(e, &v);
            }
            return;
        }
    }
    e->walk_state->constant_generations[s] = 0;
    /* A read of a never-written automatic integer has an indeterminate
	   value. Choose zero without allocating or reading a stack slot. */
    if (e->unit->options->opt && !x->b && codegen_type_is_integer(c, y->ty) &&
        !walk_type_is_in_memory_t<Target>(e, y->ty) &&
        !(e->unit->symbol_flags[s] &
          (CodegenSymbolWritten | CodegenSymbolConstantWritten |
           CodegenSymbolConstantMultiple)) &&
        !e->unit->local_needs_memory[s] &&
        !(cc::ast_type_qualifiers(y->ty) & cc::AstQualifierVolatile) &&
        !(ast_type(c, y->ty)->flags & cc::AstTypeFlagAtomic) &&
        !(y->flags & cc::AstSymbolFlagAddressTaken) &&
        y->sc != cc::AstStorageClass::Register &&
        !codegen_symbol_attributes(c, s)->cleanup) {
        e->walk_state->constant_generations[s] = e->walk_state->generation;
        e->walk_state->constant_values[s] = codegen_value_constant(0);
        return;
    }
    if (e->unit->options->opt && x->b &&
        !codegen_expression_has_side_effects(c, x->b) &&
        !codegen_symbol_attributes(c, s)->cleanup) {
        /* A side-effect-free constant initializer for a local never written. */
        cc::Value cv{};
        uint8_t f = e->unit->symbol_flags[s];

        if (!(f & (CodegenSymbolWritten | CodegenSymbolConstantMultiple)) &&
            !(cc::ast_type_qualifiers(y->ty) & cc::AstQualifierVolatile) &&
            y->sc != cc::AstStorageClass::Register &&
            (codegen_type_is_integer(c, y->ty) ||
             codegen_type_is_pointer(c, y->ty)) &&
            !walk_type_is_in_memory_t<Target>(e, y->ty) &&
            cc::eval(c, x->b, &cv) && cv.kind == cc::ValueKind::Integer &&
            (!(f & CodegenSymbolConstantWritten) ||
             (codegen_type_is_integer(c, y->ty) &&
              e->unit->constant_written_values[s] ==
                  codegen_integer_truncate(c, cv.i, y->ty)))) {
            /* (CODEGEN_SYMBOL_CONSTANT_WRITTEN: every assignment stores this same constant, as set_uncached = IS_ENABLED(...)) */
            e->walk_state->constant_generations[s] = e->walk_state->generation;
            e->walk_state->constant_values[s] = codegen_value_constant(
                codegen_integer_truncate(c, cv.i, y->ty));
            codegen::walk_debug_constant_t<Target>(
                e, s,
                static_cast<int64_t>(codegen_integer_truncate(c, cv.i, y->ty)));
            return;
        }
    }
    e->walk_state->constant_p_generations[s] = 0;
    if (e->unit->options->opt && x->b &&
        !(e->unit->symbol_flags[s] &
          (CodegenSymbolWritten | CodegenSymbolConstantWritten |
           CodegenSymbolConstantMultiple)) &&
        !e->unit->local_needs_memory[s] &&
        !(cc::ast_type_qualifiers(y->ty) & cc::AstQualifierVolatile) &&
        !(ast_type(c, y->ty)->flags & cc::AstTypeFlagAtomic) &&
        !(y->flags & cc::AstSymbolFlagAddressTaken) &&
        y->sc != cc::AstStorageClass::Register &&
        !codegen_symbol_attributes(c, s)->cleanup &&
        !walk_type_is_in_memory_t<Target>(e, y->ty) &&
        !walk_type_is_wide_t<Target>(c, y->ty) &&
        !walk_type_is_wide_t<Target>(c, ast_node(c, x->b)->ty) &&
        /* (an integer from an integer, or a float from an integer's conversion: a float's own value, a
           bit cast, takes the general path) */
        ((codegen_type_is_integer(c, y->ty) &&
          codegen_type_is_integer(c, ast_node(c, x->b)->ty)) ||
         (codegen_type_is_float(c, y->ty) &&
          ast_node(c, x->b)->op == cc::AstNodeKind::Cast &&
          ast_node(c, x->b)->cast_kind() == cc::AstCastKind::IntegerToFloat &&
          codegen_type_is_integer(c, ast_node(c, ast_node(c, x->b)->a)->ty))) &&
        ast_type_kind(c, ast_node(c, x->b)->ty) != cc::AstTypeKind::Bool &&
        ast_type_kind(c, y->ty) != cc::AstTypeKind::Bool) {
        /* a local never written: its initializer generated first; a constant (a call inlined to one, int k =
           move(2)) is the local's value, stored nowhere, and a float's (float a = move(1)) is known constant */
        uint32_t init = x->b;

        if (codegen_type_is_float(c, y->ty) &&
            ast_node(c, init)->op == cc::AstNodeKind::Cast &&
            ast_node(c, init)->cast_kind() == cc::AstCastKind::IntegerToFloat &&
            codegen_type_is_integer(c, ast_node(c, ast_node(c, init)->a)->ty) &&
            !walk_type_is_wide_t<Target>(
                c, ast_node(c, ast_node(c, init)->a)->ty) &&
            ast_type_kind(c, ast_node(c, ast_node(c, init)->a)->ty) !=
                cc::AstTypeKind::Bool)
            init =
                ast_node(c, init)
                    ->a; /* (float a = move(1): the integer converted, its constant seen) */
        CodegenValue v = walk_value_emit_t<Target>(e, init);

        if (v.kind == CodegenValueConstant) {
            if (codegen_type_is_integer(c, y->ty)) {
                CodegenValue k = walk_value_convert_t<Target>(
                    e, v, ast_node(c, init)->ty, y->ty);

                if (k.kind == CodegenValueConstant) {
                    e->walk_state->constant_generations[s] =
                        e->walk_state->generation;
                    e->walk_state->constant_values[s] = k;
                    codegen::walk_debug_constant_t<Target>(
                        e, s, static_cast<int64_t>(k.integer));
                    return;
                }
                walk_value_free_t<Target>(e, &k);
                v = codegen_value_constant(
                    0); /* (not reached: an integer's conversion of a constant folds) */
            } else
                e->walk_state->constant_p_generations[s] =
                    e->walk_state->generation;
        }
        {
            CodegenLvalue l = {.kind = CodegenLvalueFrame,
                               .align = codegen_symbol_alignment(c, s)};
            CodegenValue cv = walk_value_convert_t<Target>(
                e, v, ast_node(c, init)->ty, y->ty);

            if (!Target::op_local(e, s, &l))
                l.offset = walk_local_slot_t<Target>(e, s);
            walk_lvalue_store_t<Target>(e, &l, y->ty, &cv);
        }
        return;
    }
    {
        CodegenLvalue l = {.kind = CodegenLvalueFrame,
                           .align = codegen_symbol_alignment(c, s)};

        if (!Target::op_local(e, s, &l))
            l.offset = walk_local_slot_t<Target>(e, s);
        if (!x->b && e->unit->options->autozero &&
            codegen_type_size(c, y->ty) &&
            !(y->sc == cc::AstStorageClass::Register &&
              codegen_symbol_attributes(c, s)->asmname)) {
            /* -ftrivial-auto-var-init=zero: a local without an initializer starts as zeros
			   (a scalar by a store: it may live in a register) */
            if (walk_type_is_in_memory_t<Target>(e, y->ty) ||
                codegen_type_is_array(c, y->ty)) {
                int rd = Target::op_laddr(e, &l);

                Target::op_zero(e, rd, codegen_type_size(c, y->ty));
                Target::op_tfree(e, rd);
            } else {
                CodegenValue z = walk_value_convert_t<Target>(
                    e, codegen_value_constant(0),
                    codegen_type_primitive(cc::AstTypeKind::Int), y->ty);

                walk_lvalue_store_t<Target>(e, &l, y->ty, &z);
            }
        }
        if (!x->b && !e->unit->options->autozero)
            Target::op_undecl(e, &l, codegen_type_size(c, y->ty));
        walk_initializer_emit_t<Target>(e, &l, y->ty, x->b);
    }
    if (codegen_symbol_attributes(c, s)->cleanup) {
        WalkState *state = e->walk_state;

        if (state->cleanup_symbol_generations[s] != state->generation) {
            /* (in a statement expression, which the scan does not enter: its node's parent is
               the innermost cleanup live here) */
            uint32_t parent = 0;

            if (!state->cleanups.empty())
                parent = state->cleanup_symbol_nodes
                             [state->cleanups[state->cleanups.size() - 1]];
            codegen::walk_cleanup_node_add_t<Target>(e, s, parent);
        }
        state->cleanups.push_back(s);
    }
}

/*
 * The VLAs declared in the statements under n: their saved sp zeroed on
 * entry, so a declaration reached again (a goto back) frees the previous
 * instance first.  (One inside a statement expression is not seen: it is
 * not freed by a goto back.)
 */
template <class Target>
static void walk_vla_scan_t(CodegenContext *e, uint32_t n, uint32_t *top)
{
    cc::Unit *c = e->compile_context;
    WalkState *state = e->walk_state;
    const cc::Node *x = nullptr;

    if (!n)
        return;
    x = ast_node(c, n);
    switch (x->op) {
    case cc::AstNodeKind::Declaration: {
        const cc::Sym *y = &c->syms[x->a];

        if (y->kind == cc::AstSymbolKind::Variable &&
            y->sc != cc::AstStorageClass::Typedef &&
            y->sc != cc::AstStorageClass::Static &&
            y->sc != cc::AstStorageClass::Extern &&
            (ast_type(c, y->ty)->flags & cc::AstTypeFlagVla)) {
            CodegenLvalue l = {.kind = CodegenLvalueFrame,
                               .align = 8,
                               .offset =
                                   walk_local_slot_t<Target>(e, x->a) + 8};
            CodegenValue z = codegen_value_constant(0);
            int r = Target::op_toreg(e, &z);

            Target::op_store(e, r, &l, 8);
            Target::op_tfree(e, r);
            state->vla_zero_generations[x->a] = state->generation;
        }
        if (y->kind == cc::AstSymbolKind::Variable &&
            codegen_symbol_attributes(c, x->a)->cleanup) {
            /* (every one: one left out would not be run by a goto or
               an unwind) */
            codegen::walk_cleanup_node_add_t<Target>(e, x->a, *top);
            *top = state->cleanup_nodes
                       .size(); /* in scope for the rest of the block */
        }
        return;
    }
    case cc::AstNodeKind::Block: {
        uint32_t t = *top;

        for (uint32_t i = 0; i < x->c; i++)
            walk_vla_scan_t<Target>(e, c->lists[x->b + i], &t);
        return;
    }
    case cc::AstNodeKind::If: {
        uint32_t t = *top, u = *top;

        walk_vla_scan_t<Target>(e, x->b, &t);
        walk_vla_scan_t<Target>(e, x->c, &u);
        return;
    }
    case cc::AstNodeKind::While:
    case cc::AstNodeKind::Do:
    case cc::AstNodeKind::Switch: {
        uint32_t t = *top;

        walk_vla_scan_t<Target>(e, x->b, &t);
        return;
    }
    case cc::AstNodeKind::For: {
        uint32_t t = *top;

        /* a cleanup variable of the first clause is around the body's labels
		   (scoped_guard: the step's goto into the body runs no cleanup) */
        if (x->a && ast_node(c, x->a)->op == cc::AstNodeKind::Block)
            for (uint32_t i = 0; i < ast_node(c, x->a)->c; i++)
                walk_vla_scan_t<Target>(e, c->lists[ast_node(c, x->a)->b + i],
                                        &t);
        else
            walk_vla_scan_t<Target>(e, x->a, &t);
        walk_vla_scan_t<Target>(e, c->lists[x->c + 1], &t);
        return;
    }
    case cc::AstNodeKind::Label:
        state->label_cleanup_nodes[x->a] = *top;
        state->label_cleanup_generations[x->a] = state->generation;
        walk_vla_scan_t<Target>(e, x->c, top);
        return;
    case cc::AstNodeKind::Case:
    case cc::AstNodeKind::Default:
        walk_vla_scan_t<Target>(e, x->c, top);
        return;
    default:
        return;
    }
}

/* A discarded branch can still be entered through a C label, a switch case,
   or a label inside a GNU statement expression. Unknown forms conservatively
   keep the branch; declarations/VLA bounds need their own scope traversal. */
template <class Target>
bool walk_branch_entry_check_t(cc::Unit *c, uint32_t n, bool cases_enter)
{
    if (!n)
        return false;
    const cc::Node *x = ast_node(c, n);
    switch (x->op) {
    case cc::AstNodeKind::None:
    case cc::AstNodeKind::Number:
    case cc::AstNodeKind::BitintNumber:
    case cc::AstNodeKind::FloatNumber:
    case cc::AstNodeKind::String:
    case cc::AstNodeKind::Variable:
    case cc::AstNodeKind::LabelAddress:
    case cc::AstNodeKind::Zero:
    case cc::AstNodeKind::Goto:
    case cc::AstNodeKind::Break:
    case cc::AstNodeKind::Continue:
        return false;
    case cc::AstNodeKind::Label:
        return true;
    case cc::AstNodeKind::Case:
    case cc::AstNodeKind::Default:
        /* (a case of a switch inside the branch is entered only through that switch) */
        return cases_enter ||
               walk_branch_entry_check_t<Target>(c, x->c, cases_enter);
    case cc::AstNodeKind::Block:
    case cc::AstNodeKind::Builtin:
        for (uint32_t i = 0; i < x->c; i++)
            if (walk_branch_entry_check_t<Target>(c, c->lists[x->b + i],
                                                  cases_enter))
                return true;
        return false;
    case cc::AstNodeKind::Call:
        if (walk_branch_entry_check_t<Target>(c, x->a, cases_enter))
            return true;
        for (uint32_t i = 0; i < x->c; i++)
            if (walk_branch_entry_check_t<Target>(c, c->lists[x->b + i],
                                                  cases_enter))
                return true;
        return false;
    case cc::AstNodeKind::Member:
    case cc::AstNodeKind::Unary:
    case cc::AstNodeKind::Address:
    case cc::AstNodeKind::Dereference:
    case cc::AstNodeKind::PreIncrement:
    case cc::AstNodeKind::PreDecrement:
    case cc::AstNodeKind::PostIncrement:
    case cc::AstNodeKind::PostDecrement:
    case cc::AstNodeKind::StatementExpression:
    case cc::AstNodeKind::VaArg:
    case cc::AstNodeKind::Expression:
    case cc::AstNodeKind::Return:
    case cc::AstNodeKind::GotoIndirect:
        return walk_branch_entry_check_t<Target>(c, x->a, cases_enter);
    case cc::AstNodeKind::Cast:
        return (ast_type(c, x->ty)->flags & cc::AstTypeFlagVla) ||
               walk_branch_entry_check_t<Target>(c, x->a, cases_enter);
    case cc::AstNodeKind::Index:
    case cc::AstNodeKind::Binary:
    case cc::AstNodeKind::LogicalAnd:
    case cc::AstNodeKind::LogicalOr:
    case cc::AstNodeKind::Assign:
    case cc::AstNodeKind::Comma:
    case cc::AstNodeKind::Complex:
    case cc::AstNodeKind::While:
    case cc::AstNodeKind::Do:
        return walk_branch_entry_check_t<Target>(c, x->a, cases_enter) ||
               walk_branch_entry_check_t<Target>(c, x->b, cases_enter);
    case cc::AstNodeKind::Switch:
        return walk_branch_entry_check_t<Target>(c, x->a, cases_enter) ||
               walk_branch_entry_check_t<Target>(c, x->b, false);
    case cc::AstNodeKind::Conditional:
    case cc::AstNodeKind::If:
        return walk_branch_entry_check_t<Target>(c, x->a, cases_enter) ||
               walk_branch_entry_check_t<Target>(c, x->b, cases_enter) ||
               walk_branch_entry_check_t<Target>(c, x->c, cases_enter);
    case cc::AstNodeKind::For:
        return walk_branch_entry_check_t<Target>(c, x->a, cases_enter) ||
               walk_branch_entry_check_t<Target>(c, x->b, cases_enter) ||
               walk_branch_entry_check_t<Target>(c, c->lists[x->c],
                                                 cases_enter) ||
               walk_branch_entry_check_t<Target>(c, c->lists[x->c + 1],
                                                 cases_enter);
    case cc::AstNodeKind::Asm: {
        const cc::AstAsmStatement *a = &c->asms[x->a];
        for (uint32_t i = 0; i < a->nout + a->nin; i++)
            if (walk_branch_entry_check_t<Target>(c, a->ops[i].expr,
                                                  cases_enter))
                return true;
        return false;
    }
    case cc::AstNodeKind::Declaration: {
        /* (a VLA or a cleanup variable needs its scope walked; else only its initializer) */
        const cc::Sym *y = &c->syms[x->a];

        if (y->kind == cc::AstSymbolKind::Variable &&
            ((ast_type(c, y->ty)->flags & cc::AstTypeFlagVla) ||
             codegen_symbol_attributes(c, x->a)->cleanup))
            return true;
        return y->kind == cc::AstSymbolKind::Variable &&
               y->sc != cc::AstStorageClass::Static &&
               y->sc != cc::AstStorageClass::Extern &&
               walk_branch_entry_check_t<Target>(c, x->b, cases_enter);
    }
    default:
        return true;
    }
}

/* ---------------- switch ---------------- */

template <class Target>
static void walk_cases_collect_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    WalkState *state = e->walk_state;
    const cc::Node *x = nullptr;

    if (!n)
        return;
    x = ast_node(c, n);
    switch (x->op) {
    case cc::AstNodeKind::Case:
    case cc::AstNodeKind::Default:
        if (state->case_count == WALK_CASE_MAX)
            codegen_fatal_report(e, x->loc, "too many case labels");
        state->cases[state->case_count++] = VCC_LITERAL(
            WalkCase, x->op == cc::AstNodeKind::Case ? c->ipool[x->a] : 0,
            x->op == cc::AstNodeKind::Case ? c->ipool[x->b] : 0, n);
        walk_cases_collect_t<Target>(e, x->c);
        return;
    case cc::AstNodeKind::Block:
        for (uint32_t i = 0; i < x->c; i++)
            walk_cases_collect_t<Target>(e, c->lists[x->b + i]);
        return;
    case cc::AstNodeKind::If:
        walk_cases_collect_t<Target>(e, x->b);
        walk_cases_collect_t<Target>(e, x->c);
        return;
    case cc::AstNodeKind::While:
    case cc::AstNodeKind::Do:
        walk_cases_collect_t<Target>(e, x->b);
        return;
    case cc::AstNodeKind::For:
        walk_cases_collect_t<Target>(e, c->lists[x->c + 1]);
        return;
    case cc::AstNodeKind::Label:
        walk_cases_collect_t<Target>(e, x->c);
        return;
    default:
        return;
    }
}

/* Every terminal dispatch jumps, so laying out the right subtree first does
 * not introduce a path into the left subtree or the source-order case body. */
template <class Target>
static void walk_switch_tree_emit_t(CodegenContext *e,
                                    const EmSwitchCase *cases, uint32_t n,
                                    int r, int w, bool sg, uint32_t dflt)
{
    if (!n) {
        Target::op_jump(e, dflt);
        return;
    }
    uint32_t mid = n / 2;
    const EmSwitchCase *k = &cases[mid];
    CodegenValue v = {.kind = CodegenValueRegister,
                      .register_number = static_cast<uint8_t>(r)};
    if (n == 1 && k->lo == k->hi) {
        Target::op_cmpbr(e, lex::LexTokenEqualEqual, w, sg, v,
                         codegen_value_constant(k->lo), k->target);
        Target::op_tkeep(e, r);
        Target::op_jump(e, dflt);
        return;
    }
    uint32_t left = 0;
    if (mid) {
        left = walk_label_new_t<Target>(e);
    } else {
        left = dflt;
    }
    Target::op_cmpbr(e, lex::LexTokenLess, w, sg, v,
                     codegen_value_constant(k->lo), left);
    Target::op_tkeep(e, r);
    Target::op_cmpbr(e, lex::LexTokenLessEqual, w, sg, v,
                     codegen_value_constant(k->hi), k->target);
    Target::op_tkeep(e, r);
    walk_switch_tree_emit_t<Target>(e, k + 1, n - mid - 1, r, w, sg, dflt);
    if (mid) {
        walk_label_place_t<Target>(e, left);
        walk_switch_tree_emit_t<Target>(e, cases, mid, r, w, sg, dflt);
    }
}

/* Evaluate once; small and wide switches retain their comparison chain. */
template <class Target>
static void walk_switch_emit_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    WalkState *state = e->walk_state;
    const cc::Node *x = ast_node(c, n);
    cc::AstQualifiedType ct = ast_node(c, x->a)->ty;
    int w = 0;
    if (walk_type_size_t<Target>(c, ct) > 4) {
        w = 8;
    } else {
        w = 4;
    }
    bool sg = walk_type_is_signed_t<Target>(c, ct);
    uint32_t c0 = state->case_count, lbrk = walk_label_new_t<Target>(e),
             ldef = lbrk;
    CodegenValue v{};
    int r = 0;

    if (!codegen_expression_has_side_effects(c, x->a) &&
        !walk_type_is_in_memory_t<Target>(e, ct) &&
        walk_expression_is_constant_t<Target>(e, x->a)) {
        /* a constant (switch (sizeof(x)) in the kernel's macros): only the selected case,
		   the others dead as clang -O2 drops them (their __bad_size() calls) */
        bool on0 = state->switch_is_constant;
        uint32_t sel0 = state->switch_selected_case, sel = 0;
        I128 k = 0;

        v = walk_value_emit_t<Target>(e, x->a);
        if (v.kind == CodegenValueConstant) {
            k = codegen_integer_truncate(c, v.integer, ct);
            walk_cases_collect_t<Target>(e, x->b);
            for (uint32_t i = c0; i < state->case_count && !sel; i++)
                if (ast_node(c, state->cases[i].node)->op ==
                        cc::AstNodeKind::Case &&
                    state->cases[i].low <= k && k <= state->cases[i].high)
                    sel = state->cases[i].node;
            for (uint32_t i = c0; i < state->case_count && !sel; i++)
                if (ast_node(c, state->cases[i].node)->op ==
                    cc::AstNodeKind::Default)
                    sel = state->cases[i].node;
            state->case_count = c0;
            if (state->loop_count == WALK_LOOP_MAX)
                codegen_fatal_report(e, x->loc, "statements nested too deeply");
            state->loop[state->loop_count++] =
                VCC_LITERAL(WalkLoop, lbrk, 0, state->cleanups.size());
            state->switch_is_constant = true, state->switch_selected_case = sel;
            Target::op_jump(
                e,
                sel ? walk_case_label_get_t<Target>(e, sel)
                    : lbrk); /* (a user label before it is no fall-through) */
            e->is_reachable = false;
            walk_statement_emit_t<Target>(e, x->b);
            state->switch_is_constant = on0, state->switch_selected_case = sel0;
            state->loop_count--;
            Target::op_label(e, lbrk);
            return;
        }
        walk_value_free_t<Target>(e, &v);
    }
    v = walk_value_emit_t<Target>(e, x->a);
    r = walk_value_to_register_t<Target>(e, &v);

    walk_cases_collect_t<Target>(e, x->b);
    uint32_t count = state->case_count - c0;
    bool bitset = false;
    if (count >= 4 && count <= 65 && e->unit->options->opt &&
        !e->unit->cleanups_disabled &&
        !walk_type_is_in_memory_t<Target>(e, ct) &&
        !codegen_type_is_bitint(c, ct)) {
        EmSwitchBitsetRecipe recipe{};
        bitset = em_switch_bitset_plan(
            c, x->b, count, static_cast<unsigned>(w) * 8, sg, &recipe);
        if (bitset) {
            /* Discover the default only after the bounded proof succeeds. */
            for (uint32_t i = c0; i < state->case_count; i++)
                if (ast_node(c, state->cases[i].node)->op ==
                    cc::AstNodeKind::Default)
                    ldef =
                        walk_case_label_get_t<Target>(e, state->cases[i].node);
            Target::op_switch_bitset(
                e, r, w, &recipe, walk_case_label_get_t<Target>(e, recipe.node),
                ldef);
        }
    }
    /* a jump table or a binary search at every level, as clang's -O0 (its switch lowering
       runs there too; only bit tests wait for -O1): sqlite3VdbeExec's opcode switch was a
       chain of compares */
    bool table = false;
    if (!bitset && !e->unit->cleanups_disabled && !c->o->no_jump_tables &&
        !walk_type_is_in_memory_t<Target>(e, ct) &&
        !codegen_type_is_bitint(c, ct) && count >= 4) {
        uint32_t nc = 0;
        for (uint32_t i = c0; i < state->case_count; i++)
            nc += ast_node(c, state->cases[i].node)->op !=
                  cc::AstNodeKind::Default;
        auto *cases = static_cast<EmSwitchCase *>(
            nc >= 4 ? malloc(nc * sizeof(EmSwitchCase)) : nullptr);
        uint32_t j = 0;
        bool ranges = false;
        for (uint32_t i = c0; cases && i < state->case_count; i++) {
            WalkCase *k = &state->cases[i];
            uint32_t l = walk_case_label_get_t<Target>(e, k->node);
            if (ast_node(c, k->node)->op == cc::AstNodeKind::Default)
                ldef = l;
            else {
                cases[j++] = VCC_LITERAL(EmSwitchCase, k->low, k->high, l);
                ranges |= k->low != k->high;
            }
        }
        if (cases &&
            em_switch_prepare(cases, j, static_cast<unsigned>(w) * 8, sg) &&
            em_switch_strategy(j, cases[0].lo, cases[j - 1].hi, ranges, true) ==
                EmSwitchTable) {
            if (e->is_reachable)
                Target::op_switch_table(e, r, w, cases, j, ldef);
            table = true;
        }
        free(cases);
    }
    if (!e->unit->cleanups_disabled && count >= 8)
        for (uint32_t i = c0; i < state->case_count; i++)
            count -= ast_node(c, state->cases[i].node)->op ==
                     cc::AstNodeKind::Default;
    bool tree = !bitset && !table && !e->unit->cleanups_disabled &&
                em_switch_strategy(count, 0, 0, false, false) == EmSwitchTree &&
                !walk_type_is_in_memory_t<Target>(e, ct);
    if (tree) {
        auto *cases =
            static_cast<EmSwitchCase *>(malloc(count * sizeof(EmSwitchCase)));
        uint32_t j = 0;
        for (uint32_t i = c0; cases && i < state->case_count; i++) {
            WalkCase *k = &state->cases[i];
            uint32_t l = walk_case_label_get_t<Target>(e, k->node);
            if (ast_node(c, k->node)->op == cc::AstNodeKind::Default)
                ldef = l;
            else
                cases[j++] = VCC_LITERAL(EmSwitchCase, k->low, k->high, l);
        }
        /* A default label is not a comparison. */
        tree = cases &&
               em_switch_prepare(cases, j, static_cast<unsigned>(w) * 8, sg);
        if (tree)
            walk_switch_tree_emit_t<Target>(e, cases, j, r, w, sg, ldef);
        free(cases);
    }
    for (uint32_t i = c0; !tree && !bitset && !table && i < state->case_count;
         i++) {
        WalkCase *k = &state->cases[i];
        uint32_t l = walk_case_label_get_t<Target>(e, k->node);

        if (ast_node(c, k->node)->op == cc::AstNodeKind::Default) {
            ldef = l;
            continue;
        }
        if (walk_type_is_in_memory_t<Target>(e, ct)) {
            /* __int128: each test a 0/1 value (the value is an object, r its address) */
            CodegenValue t =
                codegen_type_is_bitint_big(c, ct)
                    ? Target::op_bigcmp(
                          e,
                          k->low == k->high ? lex::LexTokenEqualEqual
                                            : lex::LexTokenGreaterEqual,
                          ct,
                          VCC_LITERAL(CodegenValue,
                                      .kind = CodegenValueRegister,
                                      .register_number = (uint8_t)r),
                          codegen_value_constant(k->low))
                    : Target::op_wcmp(
                          e,
                          k->low == k->high ? lex::LexTokenEqualEqual
                                            : lex::LexTokenGreaterEqual,
                          sg,
                          VCC_LITERAL(CodegenValue,
                                      .kind = CodegenValueRegister,
                                      .register_number = (uint8_t)r),
                          codegen_value_constant(k->low));
            uint32_t skip = walk_label_new_t<Target>(e);

            Target::op_tkeep(e, r);
            if (k->low == k->high) {
                Target::op_brz(e, t, 4, true, l);
                continue;
            }
            Target::op_brz(e, t, 4, false, skip);
            t = codegen_type_is_bitint_big(c, ct)
                    ? Target::op_bigcmp(
                          e, lex::LexTokenLessEqual, ct,
                          VCC_LITERAL(CodegenValue,
                                      .kind = CodegenValueRegister,
                                      .register_number = (uint8_t)r),
                          codegen_value_constant(k->high))
                    : Target::op_wcmp(
                          e, lex::LexTokenLessEqual, sg,
                          VCC_LITERAL(CodegenValue,
                                      .kind = CodegenValueRegister,
                                      .register_number = (uint8_t)r),
                          codegen_value_constant(k->high));
            Target::op_tkeep(e, r);
            Target::op_brz(e, t, 4, true, l);
            walk_label_place_t<Target>(e, skip);
        } else if (k->low == k->high) {
            Target::op_cmpbr(e, lex::LexTokenEqualEqual, w, sg,
                             VCC_LITERAL(CodegenValue,
                                         .kind = CodegenValueRegister,
                                         .register_number = (uint8_t)r),
                             codegen_value_constant(k->low), l);
            Target::op_tkeep(e, r);
        } else {
            /* lo <= v <= hi */
            uint32_t skip = walk_label_new_t<Target>(e);

            Target::op_cmpbr(e, lex::LexTokenLess, w, sg,
                             VCC_LITERAL(CodegenValue,
                                         .kind = CodegenValueRegister,
                                         .register_number = (uint8_t)r),
                             codegen_value_constant(k->low), skip);
            Target::op_tkeep(e, r);
            Target::op_cmpbr(e, lex::LexTokenLessEqual, w, sg,
                             VCC_LITERAL(CodegenValue,
                                         .kind = CodegenValueRegister,
                                         .register_number = (uint8_t)r),
                             codegen_value_constant(k->high), l);
            Target::op_tkeep(e, r);
            walk_label_place_t<Target>(e, skip);
        }
    }
    state->case_count = c0;
    Target::op_tfree(e, r);
    if (!tree && !bitset && !table)
        Target::op_jump(e, ldef);
    if (state->loop_count == WALK_LOOP_MAX)
        codegen_fatal_report(e, x->loc, "statements nested too deeply");
    state->loop[state->loop_count++] =
        VCC_LITERAL(WalkLoop, lbrk, 0, state->cleanups.size());
    {
        bool on0 = state->switch_is_constant;

        state->switch_is_constant = false; /* (its cases are this switch's) */
        walk_statement_emit_t<Target>(e, x->b);
        state->switch_is_constant = on0;
    }
    state->loop_count--;
    walk_label_place_t<Target>(e, lbrk);
}

/* ---------------- statements ---------------- */

/* the jump from a loop's end back to its head: where its condition is not constant (not
   `for (;;)`, not `while (1)`), the loop may be taken to end */
template <class Target>
static void walk_loop_back_jump_t(CodegenContext *e, uint32_t condition,
                                  uint32_t head)
{
    e->finite_back_edge = condition && e->compile_context->o->finite_loops &&
                          walk_condition_fold_t<Target>(e, condition) < 0;
    Target::op_jump(e, head);
    e->finite_back_edge = false;
}

template <class Target>
static void walk_loop_push_t(CodegenContext *e, uint32_t brk, uint32_t cont)
{
    WalkState *state = e->walk_state;

    if (state->loop_count == WALK_LOOP_MAX)
        codegen_fatal_report(e, e->current_location,
                             "statements nested too deeply");
    state->loop[state->loop_count++] =
        VCC_LITERAL(WalkLoop, brk, cont, state->cleanups.size());
}

template <class Target>
static void walk_goto_emit_t(CodegenContext *e, uint32_t label)
{
    WalkState *state = e->walk_state;

    if (!state->cleanups.empty()) {
        /* the cleanups of the scopes left: those not around the target label */
        uint32_t t = 0;
        if (state->label_cleanup_generations[label] == state->generation) {
            t = state->label_cleanup_nodes[label];
        } else {
            t = 0;
        }
        uint32_t k = state->cleanups.size();

        for (; k > 0; k--) {
            uint32_t s2 = state->cleanups[k - 1],
                     id = state->cleanup_symbol_generations[s2] ==
                                  state->generation
                              ? state->cleanup_symbol_nodes[s2]
                              : 0,
                     a = t;

            while (a && a != id)
                a = state->cleanup_nodes[a - 1].parent;
            if (id && a == id)
                break;
        }
        if (state->inline_call && k < state->inline_call->cleanup_base)
            k = state->inline_call->cleanup_base;
        walk_cleanups_run_t<Target>(e, k);
    }
    Target::op_jump(e, walk_user_label_find_t<Target>(e, label));
}

/* Entering a label in a discarded branch bypasses every preceding statement.
   Keep that suffix, including its normal fallthrough, without retaining dead
   calls before the first label. Unknown containers remain conservative. */
template <class Target>
static bool walk_statement_entries_emit_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    if (!walk_branch_entry_check_t<Target>(c, n))
        return false;
    const cc::Node *x = ast_node(c, n);
    if (x->op == cc::AstNodeKind::Block) {
        /* Declarations carry cleanup/VLA scope bookkeeping even when their
		   initialization is bypassed; retain the normal block traversal. */
        for (uint32_t i = 0; i < x->c; i++)
            if (ast_node(c, c->lists[x->b + i])->op ==
                cc::AstNodeKind::Declaration) {
                walk_statement_emit_t<Target>(e, n);
                return true;
            }
        bool live = false;
        for (uint32_t i = 0; i < x->c; i++) {
            uint32_t child = c->lists[x->b + i];
            if (live)
                walk_statement_emit_t<Target>(e, child);
            else
                live = walk_statement_entries_emit_t<Target>(e, child);
        }
        return live;
    }
    if (x->op == cc::AstNodeKind::If &&
        !walk_branch_entry_check_t<Target>(c, x->a)) {
        uint32_t end = walk_label_new_t<Target>(e);
        bool left = walk_statement_entries_emit_t<Target>(e, x->b);
        if (left)
            Target::op_jump(e, end);
        bool right = walk_statement_entries_emit_t<Target>(e, x->c);
        if (left || right)
            walk_label_place_t<Target>(e, end);
        return left || right;
    }
    walk_statement_emit_t<Target>(e, n);
    return true;
}

template <class Target>
static void walk_constant_if_emit_t(CodegenContext *e, const cc::Node *x,
                                    bool truth)
{
    cc::Unit *c = e->compile_context;
    uint32_t live = truth ? x->b : x->c, dead = truth ? x->c : x->b;
    if (!walk_branch_entry_check_t<Target>(c, dead)) {
        walk_statement_emit_t<Target>(e, live);
        return;
    }
    uint32_t join = walk_label_new_t<Target>(e),
             other = walk_label_new_t<Target>(e);
    if (truth) {
        walk_statement_emit_t<Target>(e, live);
        Target::op_jump(e, join);
        walk_statement_entries_emit_t<Target>(e, dead);
    } else {
        Target::op_jump(e, other);
        walk_statement_entries_emit_t<Target>(e, dead);
        Target::op_jump(e, join);
        walk_label_place_t<Target>(e, other);
        walk_statement_emit_t<Target>(e, live);
    }
    walk_label_place_t<Target>(e, join);
}

/* A block's end: its locals are dead, their storage free for the objects
   of later blocks (whose scopes are disjoint from this one's).  VIR's slots
   rely on it too: a newer slot owns a range (SPEC-vir.md 6.8).  Not in an
   inline copy (its locals go back when the copy ends), nor in a function
   that calls setjmp (a longjmp may come back into a block left since).  The
   bindings stay: an exception's landing pad, emitted after the body, finds a
   cleanup variable's offset, and storage it shares is dead whenever the
   variable is live. */
template <class Target>
static void walk_block_locals_free_t(CodegenContext *e, const cc::Node *x)
{
    cc::Unit *c = e->compile_context;
    WalkState *state = e->walk_state;

    if (state->inline_local_depth ||
        (e->unit->function_flags[state->function_symbol] &
         CodegenNodeCallsSetjmp))
        return;
    for (uint32_t i = 0; i < x->c; i++) {
        const cc::Node *d = ast_node(c, c->lists[x->b + i]);
        uint32_t s = d->a;

        if (d->op != cc::AstNodeKind::Declaration ||
            c->syms[s].kind != cc::AstSymbolKind::Variable ||
            c->syms[s].sc == cc::AstStorageClass::Typedef ||
            c->syms[s].sc == cc::AstStorageClass::Static ||
            c->syms[s].sc == cc::AstStorageClass::Extern ||
            (ast_type(c, c->syms[s].ty)->flags & cc::AstTypeFlagVla) ||
            state->symbol_generations[s] != state->generation ||
            state->symbol_freed_generations[s] == state->generation)
            continue;
        uint64_t size = codegen_type_size(c, c->syms[s].ty);

        if (!size)
            size = 1;
        state->symbol_freed_generations[s] = state->generation;
        codegen::walk_slot_free_give(state, state->symbol_offsets[s], size);
    }
}

/* the statement being walked is in an inlined copy of a nodebug function (clang's attribute,
   <immintrin.h>'s intrinsics): it gets no line row, so its code is at its caller's line, as
   clang's */
static bool walk_in_nodebug_copy(const CodegenContext *e)
{
    for (const WalkInlineCall *call = e->walk_state->inline_call; call;
         call = call->outer)
        if (e->compile_context->syms[call->function].flags &
            cc::AstSymbolFlagNodebug)
            return true;
    return false;
}

template <class Target>
void walk_statement_emit_t(CodegenContext *e, uint32_t n)
{
    WalkState *state = e->walk_state;
    uint32_t mark = state->temporary_slot_in_use_count;

    state->statement_depth++;
    uint32_t scope =
        codegen_debug_statement_enter(e, n, state->function_symbol);

    walk_statement_emit_inner_t<Target>(e, n);
    codegen_debug_statement_leave(e, scope);
    state->statement_depth--;
    /* the statement's temporaries are free for the next ones */
    while (state->temporary_slot_in_use_count > mark) {
        WalkTemporarySlot t =
            state->temporary_slots_in_use[--state->temporary_slot_in_use_count];

        codegen::walk_slot_free_give(state, t.offset, t.size);
    }
}

template <class Target>
static void walk_statement_emit_inner_t(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    WalkState *state = e->walk_state;
    const cc::Node *x = nullptr;

    if (!n)
        return;
    x = ast_node(c, n);
    if (!e->is_reachable && !(e->unit->node_flags[n] & CodegenNodeHasLabel) &&
        x->op != cc::AstNodeKind::Block)
        return; /* unreachable and no label or case in it: nothing to generate */
    /* (in a nodebug copy the caller's statement stays the location: of the line rows, and of
       VIR's instructions, which take e->current_location) */
    if (!e->walk_state->inline_call || !codegen::walk_in_nodebug_copy(e)) {
        e->current_location = x->loc;
        if (e->unit->options->debug && x->op != cc::AstNodeKind::Block)
            [[unlikely]]
            Target::op_dbgrow(e, x->loc);
    }
    switch (x->op) {
    case cc::AstNodeKind::Block: {
        uint32_t vs =
            0; /* the block's first VLA: its saved sp is restored at the end */
        uint32_t cmark = state->cleanups.size();
        int vmark = state->vla_count;

        for (uint32_t i = 0; i < x->c; i++) {
            const cc::Node *d = ast_node(c, c->lists[x->b + i]);

            if (!vs && d->op == cc::AstNodeKind::Declaration &&
                c->syms[d->a].kind == cc::AstSymbolKind::Variable &&
                c->syms[d->a].sc != cc::AstStorageClass::Typedef &&
                c->syms[d->a].sc != cc::AstStorageClass::Static &&
                c->syms[d->a].sc != cc::AstStorageClass::Extern &&
                (ast_type(c, c->syms[d->a].ty)->flags & cc::AstTypeFlagVla))
                vs = d->a;
            uint32_t from = 0, to = 0;
            if (i && em_block_value_reuse(e, x, 0, i, &from, &to)) {
                uint32_t oldfrom = e->reuse_from, oldto = e->reuse_to;
                e->reuse_from = from;
                e->reuse_to = to;
                walk_statement_emit_t<Target>(e, c->lists[x->b + i]);
                e->reuse_from = oldfrom;
                e->reuse_to = oldto;
            } else {
                walk_statement_emit_t<Target>(e, c->lists[x->b + i]);
            }
            if (d->op == cc::AstNodeKind::Declaration &&
                c->syms[d->a].kind == cc::AstSymbolKind::Variable &&
                c->syms[d->a].sc != cc::AstStorageClass::Typedef &&
                c->syms[d->a].sc != cc::AstStorageClass::Static &&
                c->syms[d->a].sc != cc::AstStorageClass::Extern &&
                (ast_type(c, c->syms[d->a].ty)->flags & cc::AstTypeFlagVla)) {
                if (state->vla_count == WALK_CLEANUP_MAX)
                    codegen_fatal_report(e, d->loc,
                                         "too many cleanup variables in scope");
                state->vla[state->vla_count++] = d->a;
            }
        }
        state->vla_count = vmark;
        if (state->cleanups.size() > cmark) {
            walk_cleanups_run_t<Target>(e, cmark);
            state->cleanups.resize(cmark);
        }
        if (vs) {
            CodegenLvalue l = {.kind = CodegenLvalueFrame,
                               .align = 8,
                               .offset = walk_local_slot_t<Target>(e, vs) + 8};
            int r = Target::op_treg(e);

            Target::op_load(e, r, &l, 8, false);
            Target::op_spset(e, r);
            /* left the normal way: a later entry (the next turn of a loop) has nothing of
               this instance to free, and freeing to its sp would free an alloca made since */
            for (uint32_t k = 0; k < x->c; k++) {
                const cc::Node *d = ast_node(c, c->lists[x->b + k]);

                if (d->op != cc::AstNodeKind::Declaration ||
                    c->syms[d->a].kind != cc::AstSymbolKind::Variable ||
                    c->syms[d->a].sc == cc::AstStorageClass::Typedef ||
                    c->syms[d->a].sc == cc::AstStorageClass::Static ||
                    c->syms[d->a].sc == cc::AstStorageClass::Extern ||
                    !(ast_type(c, c->syms[d->a].ty)->flags &
                      cc::AstTypeFlagVla))
                    continue;
                CodegenLvalue z = {.kind = CodegenLvalueFrame,
                                   .align = 8,
                                   .offset =
                                       walk_local_slot_t<Target>(e, d->a) + 8};
                CodegenValue zero = codegen_value_constant(0);
                int rz = Target::op_toreg(e, &zero);

                Target::op_store(e, rz, &z, 8);
                Target::op_tfree(e, rz);
            }
        }
        codegen::walk_block_locals_free_t<Target>(e, x);
        return;
    }
    case cc::AstNodeKind::Expression:
        if (x->a && e->unit->options->opt &&
            !codegen_expression_has_side_effects(c, x->a)) {
            /* a plain load whose value is dropped: not even made, as clang -O2 ((void)RCU) */
            uint32_t t = x->a;

            while (ast_node(c, t)->op == cc::AstNodeKind::Cast &&
                   ast_node(c, t)->a)
                t = ast_node(c, t)->a;
            if (ast_node(c, t)->op == cc::AstNodeKind::Variable ||
                ast_node(c, t)->op == cc::AstNodeKind::Number)
                return;
        }
        if (x->a) {
            walk_discarded_emit_t<Target>(e, x->a);
        }
        return;
    case cc::AstNodeKind::Declaration:
        walk_declaration_emit_t<Target>(e, x);
        return;
    case cc::AstNodeKind::If: {
        cc::Value cv{};
        int known = walk_condition_fold_t<Target>(e, x->a);
        if (known >= 0) {
            walk_constant_if_emit_t<Target>(e, x, known);
            return;
        }
        CodegenValue test = codegen_value_none();
        uint32_t tc = x->a;

        while ((ast_node(c, tc)->op == cc::AstNodeKind::Cast &&
                ast_node(c, tc)->a) ||
               (ast_node(c, tc)->op == cc::AstNodeKind::Unary &&
                ast_node(c, tc)->aux == lex::LexTokenExclamation))
            tc = ast_node(c, tc)->a;
        /* (a call too: an inlined function or a folded builtin may give a constant,
		   if (!__builtin_strcmp(op, "<")), if (dax_mapping(m))) */
        if ((cc::eval(c, x->a, &cv) && cv.kind == cc::ValueKind::Integer) ||
            walk_expression_is_constant_t<Target>(e, x->a) ||
            ast_node(c, tc)->op == cc::AstNodeKind::Call ||
            (ast_node(c, tc)->op == cc::AstNodeKind::StatementExpression &&
             !(e->unit->node_flags[tc] &
               CodegenNodeHasLabel))) { /* (WARN_ON_ONCE(1): a constant from a statement expression) */
            /* Front-end constant_p can change after binding inline arguments.
			   Trust the generated value and retain condition effects exactly once. */
            test = walk_value_emit_t<Target>(e, x->a);
            if (test.kind == CodegenValueConstant) {
                walk_constant_if_emit_t<Target>(e, x, test.integer != 0);
                return;
            }
        }
        uint32_t lelse = walk_label_new_t<Target>(e),
                 lend = walk_label_new_t<Target>(e);

        if (test.kind == CodegenValueNone) {
            e->walk_state->condition_jumped = false;
            walk_condition_emit_t<Target>(e, x->a, false, lelse);
            if (e->walk_state->condition_jumped && e->is_reachable &&
                !(e->unit->node_flags[x->b] & CodegenNodeHasLabel)) {
                /* false whatever its operands (0 << x != 0, a dead && operand): the then branch is dead */
                e->walk_state->condition_jumped = false;
                walk_label_place_t<Target>(e, lelse);
                if (x->c)
                    walk_statement_emit_t<Target>(e, x->c);
                walk_label_place_t<Target>(e, lend);
                return;
            }
        } else {
            Target::op_brz(e,
                           walk_value_convert_t<Target>(
                               e, test, ast_node(c, x->a)->ty,
                               codegen_type_primitive(cc::AstTypeKind::Bool)),
                           4, false, lelse);
        }
        walk_statement_emit_t<Target>(e, x->b);
        if (x->c) {
            Target::op_jump(e, lend);
            walk_label_place_t<Target>(e, lelse);
            walk_statement_emit_t<Target>(e, x->c);
            walk_label_place_t<Target>(e, lend);
        } else {
            walk_label_place_t<Target>(e, lelse);
        }
        return;
    }
    case cc::AstNodeKind::While: {
        uint32_t lhead = walk_label_new_t<Target>(e),
                 lbrk = walk_label_new_t<Target>(e);

        walk_label_place_t<Target>(e, lhead);
        e->walk_state->condition_jumped = false;
        walk_condition_emit_t<Target>(e, x->a, false, lbrk);
        if (e->walk_state->condition_jumped && e->is_reachable &&
            !(e->unit->node_flags[x->b] & CodegenNodeHasLabel)) {
            /* while (!(sizeof(*p) <= 8)) qemu_build_not_reached(): false whatever its operands, the body is dead */
            e->walk_state->condition_jumped = false;
            walk_label_place_t<Target>(e, lbrk);
            return;
        }
        walk_loop_push_t<Target>(e, lbrk, lhead);
        walk_statement_emit_t<Target>(e, x->b);
        state->loop_count--;
        walk_loop_back_jump_t<Target>(e, x->a, lhead);
        walk_label_place_t<Target>(e, lbrk);
        return;
    }
    case cc::AstNodeKind::Do: {
        uint32_t lhead = walk_label_new_t<Target>(e),
                 lcont = walk_label_new_t<Target>(e),
                 lbrk = walk_label_new_t<Target>(e);

        walk_label_place_t<Target>(e, lhead);
        walk_loop_push_t<Target>(e, lbrk, lcont);
        walk_statement_emit_t<Target>(e, x->b);
        state->loop_count--;
        walk_label_place_t<Target>(e, lcont);
        walk_condition_emit_t<Target>(e, x->a, false, lbrk);
        walk_loop_back_jump_t<Target>(e, x->a, lhead);
        walk_label_place_t<Target>(e, lbrk);
        return;
    }
    case cc::AstNodeKind::For: {
        uint32_t lhead = walk_label_new_t<Target>(e),
                 lcont = walk_label_new_t<Target>(e),
                 lbrk = walk_label_new_t<Target>(e);
        uint32_t step = c->lists[x->c], body = c->lists[x->c + 1];
        uint32_t cmark =
            state->cleanups
                .size(); /* a cleanup variable declared in the first clause: the loop's scope */

        if (x->a &&
            ast_node(c, x->a)->op ==
                cc::AstNodeKind::
                    Block) /* declarations: in scope until the loop ends */
            for (uint32_t i = 0; i < ast_node(c, x->a)->c; i++)
                walk_statement_emit_t<Target>(
                    e, c->lists[ast_node(c, x->a)->b + i]);
        else
            walk_statement_emit_t<Target>(e, x->a);
        walk_label_place_t<Target>(e, lhead);
        if (x->b) {
            e->walk_state->condition_jumped = false;
            walk_condition_emit_t<Target>(e, x->b, false, lbrk);
            if (e->walk_state->condition_jumped && e->is_reachable &&
                !(e->unit->node_flags[body] & CodegenNodeHasLabel) &&
                !(step && (e->unit->node_flags[step] & CodegenNodeHasLabel))) {
                /* a condition false whatever its operands: neither the body nor the step runs */
                e->walk_state->condition_jumped = false;
                walk_label_place_t<Target>(e, lbrk);
                if (state->cleanups.size() > cmark) {
                    walk_cleanups_run_t<Target>(e, cmark);
                    state->cleanups.resize(cmark);
                }
                return;
            }
        }
        walk_loop_push_t<Target>(e, lbrk, lcont);
        walk_statement_emit_t<Target>(e, body);
        state->loop_count--;
        walk_label_place_t<Target>(e, lcont);
        if (step)
            walk_discarded_emit_t<Target>(e, step);
        walk_loop_back_jump_t<Target>(e, x->b, lhead);
        walk_label_place_t<Target>(e, lbrk);
        if (state->cleanups.size() > cmark) {
            walk_cleanups_run_t<Target>(e, cmark);
            state->cleanups.resize(cmark);
        }
        return;
    }
    case cc::AstNodeKind::Switch:
        walk_switch_emit_t<Target>(e, n);
        return;
    case cc::AstNodeKind::Case:
    case cc::AstNodeKind::Default:
        if (!state->switch_is_constant || n == state->switch_selected_case)
            walk_label_place_t<Target>(
                e, walk_case_label_get_t<Target>(
                       e, n)); /* (a constant switch: the selected case only) */
        walk_statement_emit_t<Target>(e, x->c);
        return;
    case cc::AstNodeKind::Label:
        walk_label_place_t<Target>(e, walk_user_label_find_t<Target>(e, x->a));
        if (c->labels[x->a].addr_taken)
            Target::op_named(
                e,
                reference_make(
                    CodegenReferenceLabel,
                    x->a)); /* &&label: .Ltmp.lbl.N, as data initializers name it */
        walk_statement_emit_t<Target>(e, x->c);
        return;
    case cc::AstNodeKind::Goto:
        walk_goto_emit_t<Target>(e, x->a);
        e->is_reachable =
            false; /* (what follows is dead until a label: not emitted) */
        return;
    case cc::AstNodeKind::Break:
    case cc::AstNodeKind::Continue: {
        int i = state->loop_count - 1;

        while (i >= 0 && x->op == cc::AstNodeKind::Continue &&
               !state->loop[i].continue_label)
            i--;
        if (i < 0)
            codegen_fatal_report(e, x->loc, "break/continue outside a loop");
        walk_cleanups_run_t<Target>(e, state->loop[i].cleanup_depth);
        uint32_t selected_2 = 0;
        if (x->op == cc::AstNodeKind::Break) {
            selected_2 = state->loop[i].break_label;
        } else {
            selected_2 = state->loop[i].continue_label;
        }
        Target::op_jump(e, selected_2);
        e->is_reachable = false;
        return;
    }
    case cc::AstNodeKind::Return:
        if (Target::op_tail_return(e, x->a)) {
            e->is_reachable = false;
            return;
        }
        if (state->inline_call) {
            /* an inlined call's return: the value to its slot, then past the body */
            WalkInlineCall *call = state->inline_call;
            bool cleaned = false;

            if (x->a &&
                ast_type_kind(c, call->return_type) != cc::AstTypeKind::Void) {
                const cc::Node *result = ast_node(c, x->a);
                CodegenLvalue t = {.kind = CodegenLvalueFrame,
                                   .align = call->return_slot_align,
                                   .offset = call->return_slot};

                /* The inline result slot is private until the call finishes. */
                if (result->op == cc::AstNodeKind::CompoundLiteral &&
                    result->ty == call->return_type &&
                    codegen_type_is_record(c, result->ty) &&
                    !cc::ast_type_qualifiers(result->ty) &&
                    !(ast_type(c, result->ty)->flags & cc::AstTypeFlagAtomic) &&
                    codegen_symbol_is_local_variable(c, result->b)) {
                    t.align = codegen_type_alignment(c, result->ty);
                    walk_initializer_emit_t<Target>(e, &t, result->ty,
                                                    result->a);
                    call->constant_is_ok = false;
                } else {
                    CodegenValue v = walk_value_emit_t<Target>(e, x->a);

                    /* a local returned in memory with cleanups to run: they
                       run first, and their changes are seen, as for the
                       call itself (clang returns the local in place) */
                    if (walk_type_is_in_memory_t<Target>(e,
                                                         call->return_type) &&
                        state->cleanups.size() > call->cleanup_base &&
                        result->op == cc::AstNodeKind::Variable &&
                        codegen_symbol_is_local_variable(c, result->a)) {
                        int r = walk_value_to_register_t<Target>(e, &v);
                        CodegenLvalue keep = {
                            .kind = CodegenLvalueFrame,
                            .align = 8,
                            .offset = walk_slot_temporary_t<Target>(e, 8, 8)};

                        Target::op_store(e, r, &keep, 8);
                        Target::op_tfree(e, r);
                        walk_cleanups_run_t<Target>(e, call->cleanup_base);
                        cleaned = true;
                        r = Target::op_treg(e);
                        Target::op_load(e, r, &keep, 8, false);
                        v = walk_value_from_register_t<Target>(r);
                    }
                    if (v.kind == CodegenValueConstant &&
                        (!call->any_return ||
                         (call->constant_is_ok &&
                          call->constant.integer == v.integer)) &&
                        !walk_type_is_in_memory_t<Target>(e,
                                                          call->return_type) &&
                        !codegen_type_is_float(c, call->return_type)) {
                        call->constant = v;
                    } else {
                        call->constant_is_ok = false;
                    }
                    if (walk_type_is_in_memory_t<Target>(e,
                                                         call->return_type)) {
                        WalkVolatileCopy source(
                            e, walk_volatile_object(c, x->a), false);
                        v = walk_lvalue_store_memory_t<Target>(
                            e, &t, call->return_type, v);
                        walk_value_free_t<Target>(e, &v);
                    } else {
                        int r = walk_value_to_register_t<Target>(e, &v);

                        Target::op_store(
                            e, r, &t,
                            walk_type_size_t<Target>(c, call->return_type));
                        Target::op_tfree(e, r);
                    }
                }
                call->any_return = true;
            } else if (x->a) {
                CodegenValue v = walk_value_emit_t<Target>(e, x->a);

                walk_value_free_t<Target>(e, &v);
            }
            if (!cleaned)
                walk_cleanups_run_t<Target>(e, call->cleanup_base);
            Target::op_jump(e, call->end_label);
            e->is_reachable = false;
            return;
        }
        if (x->a && walk_type_is_in_memory_t<Target>(e, state->return_type)) {
            /* the object's address; a size not a multiple of 8 through a slot of whole words */
            CodegenValue v = walk_value_emit_t<Target>(e, x->a);
            int r = walk_value_to_register_t<Target>(e, &v);
            const bool is_volatile = walk_volatile_object(c, x->a);

            if (!state->cleanups.empty() || is_volatile) {
                /* the cleanups run after the value is taken: a copy, except of a local
				   itself (clang returns it in place: the cleanups' changes are seen); a
				   volatile object is read once, into a copy too */
                if (is_volatile ||
                    !(ast_node(c, x->a)->op == cc::AstNodeKind::Variable &&
                      codegen_symbol_is_local_variable(c,
                                                       ast_node(c, x->a)->a))) {
                    CodegenLvalue t = {
                        .kind = CodegenLvalueFrame,
                        .align = 16,
                        .offset = walk_slot_temporary_t<Target>(
                            e, codegen_type_size(c, state->return_type), 16)};
                    int rt = Target::op_laddr(e, &t);

                    WalkVolatileCopy source(e, is_volatile, false);
                    Target::op_copy(e, rt, r,
                                    codegen_type_size(c, state->return_type));
                    Target::op_tfree(e, r);
                    r = rt;
                }
                walk_cleanups_run_t<Target>(e, 0);
            }

            if (!state->return_record.is_in_memory &&
                state->return_record.size % 8) {
                CodegenLvalue t = {.kind = CodegenLvalueFrame,
                                   .align = 8,
                                   .offset = walk_slot_temporary_t<Target>(
                                       e,
                                       (state->return_record.size + 7) &
                                           ~static_cast<uint64_t>(7),
                                       8)};
                int rt = Target::op_laddr(e, &t);

                Target::op_copy(e, rt, r, state->return_record.size);
                Target::op_tfree(e, r);
                r = rt;
            }
            /* (r is v's own address still where v knows what it is aligned to) */
            if (codegen_type_is_vector(c, state->return_type) &&
                state->cleanups.empty() && !is_volatile)
                codegen_copied_vector_set(e, state->return_type, v.align_log2,
                                          16);
            Target::op_retrec(e, r, &state->return_record, state->return_label);
            e->copied_vector = 0;
        } else if (x->a && ast_type_kind(c, state->return_type) !=
                               cc::AstTypeKind::Void) {
            CodegenValue v = walk_value_emit_t<Target>(e, x->a);

            if (!state->cleanups.empty()) {
                /* the value parked while the cleanups run */
                CodegenLvalue t = {.kind = CodegenLvalueFrame,
                                   .align = 8,
                                   .offset =
                                       walk_slot_temporary_t<Target>(e, 8, 8)};
                int r = walk_value_to_register_t<Target>(e, &v);

                Target::op_store(e, r, &t, 8);
                Target::op_tfree(e, r);
                walk_cleanups_run_t<Target>(e, 0);
                v = VCC_LITERAL(
                    CodegenValue, .kind = CodegenValueRegister,
                    .register_number =
                        (uint8_t)(codegen_type_is_float(c, state->return_type)
                                      ? Target::op_ftreg(e)
                                      : Target::op_treg(e)));
                Target::op_load(e, v.register_number, &t, 8, false);
            }
            Target::op_ret(e, &v, state->return_type, state->return_label);
        } else {
            if (x->a) {
                CodegenValue v = walk_value_emit_t<Target>(e, x->a);

                walk_value_free_t<Target>(e, &v);
            }
            walk_cleanups_run_t<Target>(e, 0);
            Target::op_ret(e, nullptr,
                           codegen_type_primitive(cc::AstTypeKind::Void),
                           state->return_label);
        }
        e->is_reachable = false;
        return;
    case cc::AstNodeKind::Asm: {
        const cc::AstAsmStatement *a = &c->asms[x->a];
        bool empty = a->tmpl && !*c->strs[a->tmpl - 1].s && !a->nout &&
                     !a->nin && !a->go;

        for (uint32_t i = 0; empty && i < a->nclob; i++) {
            const char *s = c->strs[a->clob[i] - 1].s;

            empty = !strcmp(s, "memory") || !strcmp(s, "cc");
        }
        if (empty) {
            /* Locals live in memory; the record preserves the sequencing point
			   for passes that will cache loads or schedule instructions. */
            Target::op_barrier(e);
            return;
        }
        Target::op_asm(e, n);
        return;
    }
    case cc::AstNodeKind::GotoIndirect: {
        CodegenValue v = walk_value_emit_t<Target>(e, x->a);

        Target::op_jumpr(e, walk_value_to_register_t<Target>(e, &v));
        return;
    }
    default:
        codegen_fatal_report(e, x->loc,
                             "x86-64: unsupported statement (node %d)",
                             static_cast<int>(x->op));
    }
}

/* ---------------- inlining ---------------- */

static constexpr uint32_t WALK_INLINE_NODE_MAX =
    40; /* AST nodes: a few statements (as arm64) */

template <class Target>
bool walk_symbol_constant_get_t(CodegenContext *e, uint32_t s, CodegenValue *v)
{
    WalkState *state = e->walk_state;

    if (state->constant_generations[s] != state->generation)
        return false;
    *v = state->constant_values[s];
    return true;
}

/*
 * As clang -O2 sees it: always_inline functions, and small inline ones (the
 * kernel and the gcc tests lean on __builtin_constant_p and folding after
 * inlining).  Not: variadic or unprototyped, recursive, a label address
 * taken (one copy only), deeper than 16.
 */
/* whether a function of type t passes or returns a 32-byte vector */
template <class Target>
static bool walk_passes_wide_vector_t(cc::Unit *c, cc::AstQualifiedType t)
{
    const cc::Ctype *ft = ast_type(c, t);

    if (codegen_type_is_vector(c, ft->base) &&
        codegen_type_size(c, ft->base) == 32)
        return true;
    for (uint32_t i = 0; i < ft->n; i++) {
        cc::AstQualifiedType p = c->types.params[ft->aux + i];
        if (codegen_type_is_vector(c, p) && codegen_type_size(c, p) == 32)
            return true;
    }
    return false;
}

/* a scalar walk_value_convert_t takes from one type to another */
static bool walk_type_is_convertible_scalar(cc::Unit *c, cc::AstQualifiedType t)
{
    return (codegen_type_is_integer(c, t) &&
            !codegen_type_is_bitint_big(c, t)) ||
           codegen_type_is_float(c, t);
}

/* a call without a prototype (a K&R definition) passes its arguments only
   promoted (char as int, float as double): a copy binds each converted to its
   parameter's type, so the call must pass one argument per parameter, each
   arithmetic for an arithmetic parameter or a pointer for a pointer, as clang
   inlines them */
static bool walk_unprototyped_call_fits(cc::Unit *c, const cc::Sym *y,
                                        uint32_t call)
{
    if (!call || ast_node(c, call)->c != ast_node(c, y->body)->aux)
        return false;
    for (uint32_t i = 0; i < ast_node(c, call)->c; i++) {
        cc::AstQualifiedType
            at = ast_node(c, c->lists[ast_node(c, call)->b + i])->ty,
            pt = c->syms[c->lists[ast_node(c, y->body)->a + i]].ty;
        bool pointers =
            codegen_type_is_pointer(c, at) && codegen_type_is_pointer(c, pt);
        if (!pointers && !(walk_type_is_convertible_scalar(c, at) &&
                           walk_type_is_convertible_scalar(c, pt)))
            return false;
    }
    return true;
}

/* a tiny static function clang would inline: no opaque inline asm, no locals aligned above 16
   (either could need registers the caller's frame holds) */
template <class Target>
bool walk_call_can_inline_t(CodegenContext *e, uint32_t s, uint32_t call)
{
    cc::Unit *c = e->compile_context;
    const cc::Sym *y = &c->syms[s];
    const cc::Ctype *ft = ast_type(c, y->ty);

    if (!(y->flags & cc::AstSymbolFlagDefined) || !y->body ||
        (ft->flags & cc::AstTypeFlagVariadic) || ast_node(c, y->body)->aux > 64)
        return false;
    /* (fmin and its like mean the library's function: math-calls computes the call) */
    if (codegen_math_function(e->unit, c, s))
        return false;
    /* #pragma STDC FENV_ACCESS ON holds for a whole VIR function: no copy of such a body in
       one without it, as LLVM's inliner refuses it (strictfp) */
    if ((codegen_body_flags(c, s) & cc::AstBodyFlagFenvAccess) &&
        !(codegen_body_flags(c, e->walk_state->function_symbol) &
          cc::AstBodyFlagFenvAccess))
        return false;
    if ((ft->flags & cc::AstTypeFlagNoPrototype) &&
        !codegen::walk_unprototyped_call_fits(c, y, call))
        return false;
    if (target_is_x64(c)) {
        uint32_t caller = 0;
        if (e->walk_state->inline_call) {
            caller = e->walk_state->inline_call->function;
        } else {
            caller = e->walk_state->function_symbol;
        }
        X86Features need = cc::x86_features_get(c, s),
                    have = cc::x86_features_get(c, caller);
        if (!x64::x86_features_subset(need, have)) {
            if (y->flags & cc::AstSymbolFlagAlwaysInline)
                for (unsigned bit = 0; bit < X86_FEATURE_COUNT; bit++)
                    if (x64::x86_feature_has(need, bit) &&
                        !x64::x86_feature_has(have, bit))
                        codegen_fatal_report(
                            e, e->current_location,
                            "always_inline function requires target feature "
                            "'%s', but the caller is compiled without it",
                            x86_feature_names[bit]);
            return false;
        }
    }
    for (uint32_t i = 0; i < ast_node(c, y->body)->aux; i++)
        if (codegen_type_is_variably_modified(
                c, c->syms[c->lists[ast_node(c, y->body)->a + i]].ty))
            return false; /* (a parameter's VLA sizes) */
    /* a copy takes its arguments as the parameters' own values: not where a
	 * redeclaration made the call pass another kind of object (a transparent
	 * union for a pointer) */
    for (uint32_t i = 0;
         call && i < ast_node(c, call)->c && i < ast_node(c, y->body)->aux; i++)
        if (codegen_type_is_record(
                c, ast_node(c, c->lists[ast_node(c, call)->b + i])->ty) !=
            codegen_type_is_record(
                c, c->syms[c->lists[ast_node(c, y->body)->a + i]].ty))
            return false;
    /* VIR passes no 32-byte vector: a static function that does is inlined
       whatever its shape, as its call would take the caller out of VIR */
    bool wide = false;
    wide = e->vir_try && target_is_x64(c) &&
           y->sc == cc::AstStorageClass::Static &&
           walk_passes_wide_vector_t<Target>(c, y->ty);
    if (!(y->flags & cc::AstSymbolFlagAlwaysInline)) {
        uint32_t lim = WALK_INLINE_NODE_MAX;

        if (!e->unit->options->opt)
            return false;
        /* (the others are inlined on VIR.  A function that needs its source may ask of what a call of it returns:
           __builtin_constant_p(f(1))) */
        if (e->saves_functions && !wide &&
            !codegen_inline_needs_source(e->unit, c, s) &&
            !codegen_inline_needs_source(e->unit, c,
                                         e->walk_state->function_symbol))
            return false;
        if (codegen_is_noinline(e->unit, y->flags))
            return false;
        if (codegen::inline_frame_too_large(e->unit, c, s))
            return false;
        /* VIR inlines an external function of this unit too, as clang, unless
		 * it is weak; the direct emitter only static and inline ones */
        bool external = !(y->flags & (cc::AstSymbolFlagInline |
                                      cc::AstSymbolFlagLinkonce)) &&
                        y->sc != cc::AstStorageClass::Static;
        bool vir_walk = false;
        vir_walk = e->vir_try;
        if (external && (!vir_walk || (y->flags & cc::AstSymbolFlagWeak)))
            return false;
        /* each copy keeps a by-value record in the caller's frame, one per
		 * call: a large one stays a call (gcc bounds the frame's growth) */
        for (uint32_t i = 0; external && i < ast_node(c, y->body)->aux; i++) {
            cc::AstQualifiedType pt =
                c->syms[c->lists[ast_node(c, y->body)->a + i]].ty;

            if (codegen_type_is_record(c, pt) && codegen_type_size(c, pt) > 256)
                return false;
        }
        /* VIR: per call site by the callee's size with the callees it inlines itself
		   (codegen_inline_size, bottom-up as LLVM), so nested copies cannot grow exponentially; a
		   static function called once is its only copy, so inlined up to a large body
		   (clang's last-call-to-static bonus) */
        if (e->vir_try && e->unit->inline_sizes) {
            uint32_t caller = 0;
            if (e->walk_state->inline_call) {
                caller = e->walk_state->inline_call->function;
            } else {
                caller = e->walk_state->function_symbol;
            }
            /* Keep the ordinary/context budget when the caller already
			 * exceeds the large-copy budget: even one copy can grow its
			 * allocation unit and register pressure substantially. */
            bool once = false;
            uint32_t size = 0;

            codegen_function_walk_ensure(e->unit, c, caller);
            once =
                (e->unit->once[s] & 1) &&
                y->sc == cc::AstStorageClass::Static &&
                !codegen_symbol_attributes(c, s)->used &&
                e->unit->function_node_counts[caller] <= walk_inline_once_max;
            lim = walk_inline_vir_max;
            if (once)
                lim = walk_inline_once_max;
            /* codegen_inline_size includes the same constant-argument sites bottom-up,
			 * so selected nested copies are included in the caller's bound. */
            if (once) {
                size = 0;
            } else {
                size = codegen_inline_size(e->unit, c, s);
            }
            if (!once && size > lim &&
                size <= walk_inline_constant_factor * walk_inline_vir_max &&
                codegen_inline_has_constant_argument(e->unit, c, s, call))
                lim = walk_inline_constant_factor * walk_inline_vir_max;
            codegen_function_prepass_request(e, s);
            if (!once && !wide && size > lim)
                return false;
            if (wide)
                lim = walk_inline_once_max;
        }
        codegen_function_prepass_request(e, s);
        if (e->unit->function_node_counts[s] > lim)
            return false; /* (a tiny static function too, as clang: an empty stub drops its arguments) */
        if (!wide &&
            !(y->flags &
              (cc::AstSymbolFlagInline | cc::AstSymbolFlagLinkonce)) &&
            !codegen_statement_is_tiny(c, y->body, true))
            return false;
    }
    codegen_function_walk_ensure(e->unit, c, s);
    if (e->unit->symbol_flags[s] & CodegenSymbolNoInline)
        return false;
    /* VIR names each address-taken label once per function: no copies */
    if (e->vir_try && (e->unit->function_flags[s] & CodegenNodeLabelAddress))
        return false;
    if (e->vir_try && e->unit->once && (e->unit->once[s] & 2))
        return false; /* (calls setjmp: prepass.c) */
    if (s == e->walk_state->function_symbol || e->walk_state->depth >= 16)
        return false;
    if (e->vir_try && e->unit->inline_sizes &&
        codegen_recursion_group(e->unit, c, s) ==
            codegen_recursion_group(e->unit, c,
                                    e->walk_state->inline_call
                                        ? e->walk_state->inline_call->function
                                        : e->walk_state->function_symbol))
        return false; /* (its own recursion group: codegen_recursion_group) */
    for (WalkInlineCall *walk_inline_call = e->walk_state->inline_call;
         walk_inline_call; walk_inline_call = walk_inline_call->outer)
        if (walk_inline_call->function == s)
            return false;
    return true;
}

template <class Target>
CodegenValue walk_call_inline_t(CodegenContext *e, uint32_t n, uint32_t s)
{
    cc::Unit *c = e->compile_context;
    WalkState *state = e->walk_state;
    const cc::Node *x = ast_node(c, n), *body = ast_node(c, c->syms[s].body);
    /* (this copy's labels are no control flow of the caller's) */
    bool caller_in_entry =
        state->inline_call &&
        state->inline_call->entry_labels == state->label_count;
    WalkInlineCall call = {.outer = state->inline_call,
                           .function = s,
                           .end_label = walk_label_new_t<Target>(e),
                           .call = n,
                           .return_type = ast_type(c, c->syms[s].ty)->base,
                           .cleanup_base = state->cleanups.size(),
                           .vla_base = state->vla_count,
                           .constant_is_ok = true};
    uint32_t inst0 = state->instance;
    int64_t saved_sp = 0;
    CodegenValue res{};

    uint32_t lmark = 0;

    memcpy(call.caller_array_elements, state->array_elements,
           sizeof call.caller_array_elements),
        call.caller_array_element_count = state->array_element_count;
    codegen_function_prepass_request(e, s);
    if (ast_type_kind(c, call.return_type) != cc::AstTypeKind::Void) {
        uint64_t size = codegen_type_size(c, call.return_type);
        if (!size)
            size = 8;
        call.return_slot_align =
            std::max<uint32_t>(codegen_type_alignment(c, call.return_type), 8);
        call.return_slot =
            walk_slot_temporary_t<Target>(e, size, call.return_slot_align);
    }
    /* the arguments in order, each parked (a constant kept), then bound to the parameters: an
	   argument that inlines the same function again cannot overwrite them */
    {
        std::array<CodegenValue, 64> av;
        std::array<int64_t, 64> as;

        for (uint32_t i = 0; i < body->aux; i++) {
            uint32_t p = c->lists[body->a + i];
            cc::AstQualifiedType pt = c->syms[p].ty;
            /* an argument the copy never reads, without side effects: not evaluated, as clang
			   (the kernel's __acquire_shared_ctx_lock(RCU): RCU is an extern never defined) */
            CodegenValue v =
                i < x->c && ((e->unit->symbol_flags[p] & CodegenSymbolUsed) ||
                             codegen_expression_has_side_effects(
                                 c, c->lists[x->b + i]) ||
                             walk_type_is_in_memory_t<Target>(e, pt) ||
                             codegen_type_is_float(c, pt))
                    ? walk_value_emit_t<Target>(e, c->lists[x->b + i])
                    : codegen_value_constant(0);
            /* (unprototyped: the argument promoted, the parameter as declared) */
            if (i < x->c && (ast_type(c, c->syms[s].ty)->flags &
                             cc::AstTypeFlagNoPrototype))
                v = walk_value_convert_t<Target>(
                    e, v, ast_node(c, c->lists[x->b + i])->ty, pt);

            as[i] = 0;
            /* (an address constant, &key, stays one too: an asm "i" operand in the copy) */
            bool kaddr = v.kind == CodegenValueAddress &&
                         codegen_type_is_pointer(c, pt) &&
                         !walk_symbol_address_may_be_zero_t<Target>(c, v);

            if ((v.kind != CodegenValueConstant && !kaddr) ||
                walk_type_is_in_memory_t<Target>(e, pt) ||
                codegen_type_is_float(c, pt)) {
                CodegenLvalue l = {
                    .kind = CodegenLvalueFrame,
                    .align = 8,
                    .offset = walk_slot_temporary_t<Target>(
                        e,
                        codegen_type_size(c, pt) ? codegen_type_size(c, pt) : 8,
                        codegen_type_alignment(c, pt) < 8
                            ? 8
                            : codegen_type_alignment(c, pt))};

                as[i] = l.offset;
                if (walk_type_is_in_memory_t<Target>(e, pt)) {
                    WalkVolatileCopy source(
                        e,
                        i < x->c && walk_volatile_object(c, c->lists[x->b + i]),
                        false);
                    v = walk_lvalue_store_memory_t<Target>(e, &l, pt, v);
                    walk_value_free_t<Target>(e, &v);
                } else {
                    int r = walk_value_to_register_t<Target>(e, &v);

                    Target::op_store(e, r, &l, walk_type_size_t<Target>(c, pt));
                    Target::op_tfree(e, r);
                }
            }
            av[i] = v;
        }
        /* (after the arguments: a compound literal among them lives as long
		   as the caller's block, not as this copy) */
        lmark = state->local_slot_count;
        state->inline_local_depth++;
        for (uint32_t i = 0; i < body->aux; i++) {
            uint32_t p = c->lists[body->a + i];
            cc::AstQualifiedType pt = c->syms[p].ty;
            CodegenLvalue l{},
                t = {.kind = CodegenLvalueFrame, .align = 8, .offset = as[i]};
            CodegenValue v{};

            if (!as[i] &&
                !(e->unit->symbol_flags[p] &
                  (CodegenSymbolWritten | CodegenSymbolConstantWritten)) &&
                !(cc::ast_type_qualifiers(pt) & cc::AstQualifierVolatile) &&
                !codegen_symbol_attributes(c, p)->cleanup) {
                state->constant_generations[p] = state->generation;
                state->constant_values[p] =
                    av[i].kind == CodegenValueAddress
                        ? av[i]
                        : codegen_value_constant(
                              codegen_integer_truncate(c, av[i].integer, pt));
                continue;
            }
            /* the home the copy's body reads: a lowering's variable of the copy's own instance
			   (VIR), else the frame slot */
            state->instance = state->instance_count + 1;
            if (!Target::op_local(e, p, &l))
                l = VCC_LITERAL(CodegenLvalue, .kind = CodegenLvalueFrame,
                                .align = codegen_symbol_alignment(c, p),
                                .offset = walk_local_slot_t<Target>(e, p));
            state->instance = inst0;
            state->constant_generations[p] = 0;
            if ((av[i].kind == CodegenValueConstant ||
                 (av[i].kind == CodegenValueAddress &&
                  codegen_type_is_pointer(c, pt) &&
                  !walk_symbol_address_may_be_zero_t<Target>(c, av[i]))) &&
                !walk_type_is_in_memory_t<Target>(e, pt) &&
                !codegen_type_is_float(c, pt) &&
                state->parameter_constant_count < 16) {
                int k = 0;

                for (int j = 0; j < state->parameter_constant_count;
                     j++) /* (an earlier copy's binding) */
                    if (state->parameter_constants[j].symbol == p)
                        state->parameter_constants[j] =
                            state->parameter_constants
                                [--state->parameter_constant_count],
                        j--;
                k = state->parameter_constant_count++;
                state->parameter_constants[k].symbol = p,
                state->parameter_constants[k].generation = state->generation,
                state->parameter_constants[k].instance = 0,
                state->parameter_constants[k].value = av[i];
            }
            v = as[i] ? walk_lvalue_reload_t<Target>(e, &t, pt) : av[i];
            if (walk_type_is_in_memory_t<Target>(e, pt)) {
                v = walk_lvalue_store_memory_t<Target>(e, &l, pt, v);
                walk_value_free_t<Target>(e, &v);
            } else {
                int r = walk_value_to_register_t<Target>(e, &v);

                Target::op_store(e, r, &l, walk_type_size_t<Target>(c, pt));
                Target::op_tfree(e, r);
            }
        }
    }
    {
        /* the body's cleanup scopes and VLAs, under the caller's innermost cleanup */
        uint32_t top = 0;

        if (!state->cleanups.empty()) {
            uint32_t cs = state->cleanups[state->cleanups.size() - 1];

            if (state->cleanup_symbol_generations[cs] == state->generation) {
                top = state->cleanup_symbol_nodes[cs];
            } else {
                top = 0;
            }
        }
        walk_vla_scan_t<Target>(e, c->syms[s].body, &top);
    }
    /* alloca belongs to this function instance, including its early returns. */
    if (e->unit->function_flags[s] & CodegenNodeHasAlloca) {
        CodegenLvalue l = {.kind = CodegenLvalueFrame,
                           .align = 8,
                           .offset = saved_sp =
                               walk_slot_temporary_t<Target>(e, 8, 8)};
        int r = Target::op_spget(e);
        Target::op_store(e, r, &l, 8);
        Target::op_tfree(e, r);
    }
    state->instance = ++state->instance_count;
    state->inline_call = &call;
    state->depth++;
    /* -g: the copy's instructions are in a DW_TAG_inlined_subroutine; after
       it, the caller's statement goes on */
    uint32_t call_location = e->current_location;
    /* (at the callee's name, as clang: the call's own place is its paren) */
    uint32_t call_place = x->loc;
    if (x->a && ast_node(c, x->a)->loc)
        call_place = ast_node(c, x->a)->loc;
    /* (a nodebug function, and what is inlined into it, has no frame, as clang's: a
       profile counts its code for the caller) */
    uint32_t outer_call = e->debug_inline_current;

    if (!codegen::walk_in_nodebug_copy(e))
        outer_call = codegen::debug_inline_enter(e, s, call_place);
    /* (the body's branches decide nothing for a condition the call is in: a
	   while (1) in it would make the caller's if drop its then branch) */
    bool condition_jumped = state->condition_jumped;
    call.entry_labels = state->label_count;
    walk_statement_emit_t<Target>(e, c->syms[s].body);
    state->condition_jumped = condition_jumped;
    state->depth--;
    state->inline_local_depth--;
    /* the copy's locals and parameters are dead: their slots free, the symbols unbound */
    while (state->local_slot_count > lmark) {
        WalkLocalSlotEntry l = state->local_slots[--state->local_slot_count];

        state->symbol_generations[l.symbol] = 0;
        codegen::walk_slot_free_give(state, l.offset, l.size);
    }
    state->inline_call = call.outer;
    state->instance = inst0;
    codegen::debug_inline_leave(e, outer_call);
    e->current_location = call_location;
    walk_label_place_t<Target>(e, call.end_label);
    if (caller_in_entry)
        call.outer->entry_labels = state->label_count;
    if (saved_sp) {
        CodegenLvalue l = {
            .kind = CodegenLvalueFrame, .align = 8, .offset = saved_sp};
        int r = Target::op_treg(e);
        Target::op_load(e, r, &l, 8, false);
        Target::op_spset(e, r);
    }
    /* the callee cannot touch the caller's non-escaping local arrays: their known
	   elements (the snapshot at the call) hold past the copy's labels */
    memcpy(state->array_elements, call.caller_array_elements,
           sizeof call.caller_array_elements),
        state->array_element_count = call.caller_array_element_count;
    if (ast_type_kind(c, call.return_type) == cc::AstTypeKind::Void)
        return codegen_value_constant(0);
    if (call.any_return && call.constant_is_ok)
        return call.constant;
    {
        CodegenLvalue t = {.kind = CodegenLvalueFrame,
                           .align = call.return_slot_align,
                           .offset = call.return_slot};

        if (walk_type_is_in_memory_t<Target>(e, call.return_type))
            return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                               .register_number =
                                   (uint8_t)Target::op_laddr(e, &t));
        res =
            VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                        .register_number =
                            (uint8_t)(codegen_type_is_float(c, call.return_type)
                                          ? Target::op_ftreg(e)
                                          : Target::op_treg(e)));
        Target::op_load(e, res.register_number, &t,
                        walk_type_size_t<Target>(c, call.return_type),
                        walk_type_is_signed_t<Target>(c, call.return_type));
        return res;
    }
}

/* ---------------- the function ---------------- */

template <class Target>
static bool walk_function_is_main_t(cc::Unit *c, uint32_t s)
{
    const cc::Sym *y = &c->syms[s];

    return y->depth == 0 && y->sc != cc::AstStorageClass::Static &&
           codegen_identifier_is(y->name, "main");
}

template <class Target>
static void walk_function_emit_t(CodegenContext *e, uint32_t s)
{
    cc::Unit *c = e->compile_context;
    const cc::Sym *y = &c->syms[s];
    const cc::Ctype *ft = ast_type(c, y->ty);
    const cc::Node *body = ast_node(c, y->body);
    WalkState *state = walk_state_get_t<Target>(e);
    /* (a naked function's parameters are where its caller left them) */
    const bool naked = codegen_function_is_naked(c, s);
    const uint32_t parameter_count = naked ? 0 : body->aux;
    /* NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init): filled per parameter before it is read */
    std::array<WalkArgument, 256> pabuf;
    auto *pa = static_cast<WalkArgument *>(
        parameter_count > pabuf.size()
            ? malloc(static_cast<size_t>(parameter_count) *
                     sizeof(WalkArgument))
            : pabuf.data());

    codegen_function_prepass_request(e, s);
    state->generation++;
    state->frame_offset = 0;
    codegen_debug_function_begin(e);
    state->frame_alignment = 16;
    state->temporary_slot_in_use_count = state->temporary_slot_free_count =
        state->statement_depth = state->local_slot_count =
            state->inline_local_depth = 0;
    state->label_count = 0;
    state->loop_count = 0;
    state->case_count = 0;
    state->return_type = ft->base;
    state->function_symbol = s;
    state->return_record = VCC_LITERAL(WalkArgument, 0);
    state->cleanups.clear();
    state->vla_count = 0;
    state->instance = 0;
    state->inline_call = nullptr;
    state->depth = 0;
    e->top_symbol = s;
    e->is_reachable = true;
    e->has_calls = false;
    e->current_location = y->loc;
    if (VSETJMP(e->bail_jump)) {
        if (pa != pabuf.data())
            free(pa);
        return; /* efatal: the function is not emitted, the error counted */
    }
    Target::op_begin(e, s);
    if (!pa)
        codegen_fatal_report(e, y->loc, "out of memory");
    state->canary =
        e->unit->options->sprot && !(codegen_symbol_attributes(c, s)->flags &
                                     cc::CcAttributeFlagNoStackProtector);
    if (ast_type_kind(c, state->return_type) != cc::AstTypeKind::Void) {
        cc::AstTypeKind k = ast_type_kind(c, state->return_type);

        if (((k == cc::AstTypeKind::Int128 || k == cc::AstTypeKind::Uint128) &&
             !Target::op_i128mem()))
            codegen_fatal_report(e, y->loc,
                                 "x86-64: this return type is not supported "
                                 "yet");
    }
    state->return_label = walk_label_new_t<Target>(e);
    Target::op_locals_begin(e, s);
    em_abi(e, y->ty);
    const bool result_in_memory =
        !naked && walk_type_is_in_memory_t<Target>(e, state->return_type);
    if (result_in_memory) {
        Target::op_classify(e, state->return_type, &state->return_record,
                            false);
        state->return_record.slot = walk_slot_temporary_t<Target>(
            e, 8, 8); /* (memory: the hidden pointer's slot) */
    }
    /* Parameters: slots unless the lowering selected a persistent register home. */
    for (uint32_t i = 0; i < parameter_count; i++) {
        uint32_t p = c->lists[body->a + i];
        cc::AstQualifiedType pt = c->syms[p].ty;
        cc::AstTypeKind k = ast_type_kind(c, pt);

        if (((k == cc::AstTypeKind::Int128 || k == cc::AstTypeKind::Uint128) &&
             !Target::op_i128mem()))
            codegen_fatal_report(e, c->syms[p].loc,
                                 "x86-64: this parameter type is not supported "
                                 "yet");
        if ((ft->flags & cc::AstTypeFlagNoPrototype) &&
            k == cc::AstTypeKind::Float)
            pt = codegen_type_primitive(
                cc::AstTypeKind::
                    Double); /* K&R: received as the caller promoted it */
        Target::op_classify(e, pt, &pa[i], false);
        if (ft->flags & cc::AstTypeFlagVariadic)
            virbuild_variadic_argument(e, &pa[i]);
        CodegenLvalue home{};
        if (Target::op_local(e, p, &home)) {
            pa[i].slot = 0;
        } else if (Target::op_byref(e, p)) {
            pa[i].slot =
                walk_slot_permanent_kind_t<Target>(e, 8, 8, WalkSlotParameter);
        } else {
            pa[i].slot = walk_slot_permanent_kind_t<Target>(
                e,
                pa[i].size > 8 ? (pa[i].size + 7) & ~static_cast<uint64_t>(7)
                               : 8,
                pa[i].align, WalkSlotParameter);
        } /* (sdepth is 0: walk_slot_temporary was walk_slot_permanent) */
    }
    em_abi(e, y->ty);
    Target::op_params(e, pa, static_cast<int>(parameter_count),
                      result_in_memory ? &state->return_record : nullptr,
                      !naked && (ft->flags & cc::AstTypeFlagVariadic) != 0);
    for (uint32_t i = 0; i < parameter_count; i++) {
        uint32_t p = c->lists[body->a + i];

        state->symbol_generations[p] = state->generation;
        state->symbol_offsets[p] = pa[i].slot;
        /* (-g: a byref parameter's slot holds the address of the caller's
		   copy) */
        if (pa[i].slot) {
            bool byref = Target::op_byref(e, p);
            codegen_debug_local_add(e, p, pa[i].slot, false, byref);
        }
        /* (a parameter in a lowering's variable, VIR's: op_params narrowed it) */
        if ((ft->flags & cc::AstTypeFlagNoPrototype) && pa[i].slot &&
            ast_type_kind(c, c->syms[p].ty) == cc::AstTypeKind::Float) {
            /* the double narrowed to the float the parameter is, in place */
            CodegenLvalue l = {
                .kind = CodegenLvalueFrame, .align = 8, .offset = pa[i].slot};
            CodegenValue v = {.kind = CodegenValueRegister,
                              .register_number =
                                  static_cast<uint8_t>(Target::op_ftreg(e))};
            int r = 0;

            Target::op_load(e, v.register_number, &l, 8, false);
            v = Target::op_cvt(e, v,
                               codegen_type_primitive(cc::AstTypeKind::Double),
                               codegen_type_primitive(cc::AstTypeKind::Float));
            r = v.register_number;
            Target::op_store(e, r, &l, 4);
            Target::op_tfree(e, r);
        }
    }
    for (uint32_t i = 0; i < parameter_count;
         i++) { /* int (*a)[n]: n as on entry */
        cc::AstQualifiedType pt = c->syms[c->lists[body->a + i]].ty;

        if (codegen_type_is_variably_modified(c, pt)) [[unlikely]]
            walk_vla_sizes_evaluate_t<Target>(e, pt, true);
    }
    state->cleanup_nodes.clear();
    {
        uint32_t top = 0;

        walk_vla_scan_t<Target>(e, y->body, &top);
    }
    /* exceptions: a function with cleanup variables gets an exception table (every call's bounds, the
	   landing pads that run the cleanups live there): x86-64's direct emitter, and VIR's invokes and
	   landing pads (codegen/vir/exceptions.cpp) */
    state->eh_sites.clear();
    state->eh_marks = 0, state->eh_in_pads = 0;
    state->eh_lsda.clear();
    state->eh_vir = 0;
    state->eh_cleanup_limit = INT32_MAX;
    state->eh_fn = e->unit->options->eh &&
                   (e->unit->options->cfi || target_is_wasm(c)) &&
                   (e->unit->function_flags[s] & CodegenNodeHasCleanup) &&
                   c->eh_resume_sym;
    em_tail_sites_find(e, s);
    walk_statement_emit_t<Target>(e, y->body);
    if (naked) /* (the assembly has returned) */
        Target::op_trap(e);
    else if (walk_function_is_main_t<Target>(c, s) &&
             ast_type_kind(c, state->return_type) == cc::AstTypeKind::Int) {
        CodegenValue z = codegen_value_constant(0);

        Target::op_ret(
            e, &z, codegen_type_primitive(cc::AstTypeKind::Int),
            state->return_label); /* falling off the end of main returns 0 */
    }
    if (state->eh_fn)
        Target::op_eh_pads(e); /* (before the return label, jumped over) */
    walk_label_place_t<Target>(e, state->return_label);
    Target::op_finish(e, s);
    if (pa != pabuf.data())
        free(pa);
}

/* for the walker files compiled on their own */
template bool walk_branch_entry_check_t<VirbuildWalkTarget>(cc::Unit *c,
                                                            uint32_t n,
                                                            bool cases_enter);
template bool walk_call_can_inline_t<VirbuildWalkTarget>(CodegenContext *e,
                                                         uint32_t s,
                                                         uint32_t call);
template CodegenValue walk_call_inline_t<VirbuildWalkTarget>(CodegenContext *e,
                                                             uint32_t n,
                                                             uint32_t s);
template void walk_cleanups_run_t<VirbuildWalkTarget>(CodegenContext *e,
                                                      uint32_t to);
template void walk_initializer_emit_t<VirbuildWalkTarget>(
    CodegenContext *e, const CodegenLvalue *d, cc::AstQualifiedType t,
    uint32_t init);
template uint32_t walk_label_new_t<VirbuildWalkTarget>(CodegenContext *e);
template void walk_label_place_t<VirbuildWalkTarget>(CodegenContext *e,
                                                     uint32_t label);
template int64_t walk_slot_permanent_t<VirbuildWalkTarget>(CodegenContext *e,
                                                           uint64_t size,
                                                           uint32_t align);
template int64_t
walk_slot_permanent_kind_t<VirbuildWalkTarget>(CodegenContext *e, uint64_t size,
                                               uint32_t align, int kind);
template int64_t walk_slot_temporary_t<VirbuildWalkTarget>(CodegenContext *e,
                                                           uint64_t size,
                                                           uint32_t align);
template WalkState *walk_state_get_t<VirbuildWalkTarget>(CodegenContext *e);
template void walk_statement_emit_t<VirbuildWalkTarget>(CodegenContext *e,
                                                        uint32_t n);
template bool walk_symbol_constant_get_t<VirbuildWalkTarget>(CodegenContext *e,
                                                             uint32_t s,
                                                             CodegenValue *v);

/* what code outside the walker calls: this instantiation's target */
void virbuild_walk_call_slot_argument(CodegenContext *e, uint32_t fn,
                                      int64_t slot)
{
    walk_call_slot_argument_t<VirbuildWalkTarget>(e, fn, slot);
}

void virbuild_walk_cleanup_call(CodegenContext *e, uint32_t s)
{
    walk_cleanup_call_t<VirbuildWalkTarget>(e, s);
}

void virbuild_walk_context_free(CodegenContext *e)
{
    walk_context_free_t<VirbuildWalkTarget>(e);
}

uint32_t virbuild_walk_eh_call_node(CodegenContext *e)
{
    return walk_eh_call_node_t<VirbuildWalkTarget>(e);
}

uint32_t virbuild_walk_label_new(CodegenContext *e)
{
    return walk_label_new_t<VirbuildWalkTarget>(e);
}

void virbuild_walk_function_emit(CodegenContext *e, uint32_t s)
{
    walk_function_emit_t<VirbuildWalkTarget>(e, s);
}

WalkState *virbuild_walk_state(CodegenContext *e)
{
    return walk_state_get_t<VirbuildWalkTarget>(e);
}

int64_t virbuild_walk_slot_permanent(CodegenContext *e, uint64_t size,
                                     uint32_t align)
{
    return walk_slot_permanent_t<VirbuildWalkTarget>(e, size, align);
}

int64_t virbuild_walk_slot_temporary(CodegenContext *e, uint64_t size,
                                     uint32_t align)
{
    return walk_slot_temporary_t<VirbuildWalkTarget>(e, size, align);
}

void virbuild_walk_initializer_emit(CodegenContext *e, const CodegenLvalue *d,
                                    cc::AstQualifiedType t, uint32_t init)
{
    walk_initializer_emit_t<VirbuildWalkTarget>(e, d, t, init);
}

uint32_t virbuild_walk_user_label_find(CodegenContext *e, uint32_t l)
{
    return walk_user_label_find_t<VirbuildWalkTarget>(e, l);
}

int64_t walk_slot_permanent(CodegenContext *e, uint64_t size, uint32_t align)
{
    return walk_slot_permanent_t<VirbuildWalkTarget>(e, size, align);
}
} // namespace codegen

} // extern "C++"
