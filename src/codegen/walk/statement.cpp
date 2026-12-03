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
#include "common/vector.h"
#include "common/literal.h"
#include "walk.h"
#include "templates.h"
#include "common/span.h"

/* ---------------- state ---------------- */

/* Array element constants are local to a straight-line region. Forget them at
   every control-flow join/loop header rather than guessing predecessor facts. */
template <class Target>
void walk_label_place_t(codegen_context *e, uint32_t label)
{
    e->known_values_valid = 0;
    Target::op_label(e, label);
}

template <class Target> walk_state *walk_state_get_t(codegen_context *e)
{
    cc::Context *c = e->compile_context;
    walk_state *W = e->walk_state;

    if (!W) {
        W = static_cast<walk_state *>(calloc(1, sizeof *W));
        W->cases = static_cast<walk_case *>(
            codegen_memory_reserve(WALK_CASE_MAX * sizeof(walk_case)));
        e->walk_state = W;
    }
    if (!W->symbol_generations) {
        /* sized for this TU (gen-tagged: never cleared); one TU per ecx */
        W->symbol_generations = static_cast<uint32_t *>(codegen_memory_reserve(
            (static_cast<size_t>(c->nsym) + 64) * sizeof(uint32_t)));
        W->symbol_freed_generations =
            static_cast<uint32_t *>(codegen_memory_reserve(
                (static_cast<size_t>(c->nsym) + 64) * sizeof(uint32_t)));
        W->symbol_offsets = static_cast<int64_t *>(codegen_memory_reserve(
            (static_cast<size_t>(c->nsym) + 64) * sizeof(int64_t)));
        W->label_generations = static_cast<uint32_t *>(codegen_memory_reserve(
            (static_cast<size_t>(c->nlabel) + 64) * sizeof(uint32_t)));
        W->user_labels = static_cast<uint32_t *>(codegen_memory_reserve(
            (static_cast<size_t>(c->nlabel) + 64) * sizeof(uint32_t)));
        W->case_generations = static_cast<uint32_t *>(codegen_memory_reserve(
            (static_cast<size_t>(c->nnode) + 64) * sizeof(uint32_t)));
        W->case_labels = static_cast<uint32_t *>(codegen_memory_reserve(
            (static_cast<size_t>(c->nnode) + 64) * sizeof(uint32_t)));
        W->constant_generations =
            static_cast<uint32_t *>(codegen_memory_reserve(
                (static_cast<size_t>(c->nsym) + 64) * sizeof(uint32_t)));
        W->constant_values =
            static_cast<codegen_value *>(codegen_memory_reserve(
                (static_cast<size_t>(c->nsym) + 64) * sizeof(codegen_value)));
        W->constant_p_generations =
            static_cast<uint32_t *>(codegen_memory_reserve(
                (static_cast<size_t>(c->nsym) + 64) * sizeof(uint32_t)));
        W->label_instances = static_cast<uint32_t *>(codegen_memory_reserve(
            (static_cast<size_t>(c->nlabel) + 64) * sizeof(uint32_t)));
        W->case_instances = static_cast<uint32_t *>(codegen_memory_reserve(
            (static_cast<size_t>(c->nnode) + 64) * sizeof(uint32_t)));
        W->cleanup_symbol_nodes =
            static_cast<uint32_t *>(codegen_memory_reserve(
                (static_cast<size_t>(c->nsym) + 64) * sizeof(uint32_t)));
        W->cleanup_symbol_generations =
            static_cast<uint32_t *>(codegen_memory_reserve(
                (static_cast<size_t>(c->nsym) + 64) * sizeof(uint32_t)));
        W->label_cleanup_nodes = static_cast<uint32_t *>(codegen_memory_reserve(
            (static_cast<size_t>(c->nlabel) + 64) * sizeof(uint32_t)));
        W->label_cleanup_generations =
            static_cast<uint32_t *>(codegen_memory_reserve(
                (static_cast<size_t>(c->nlabel) + 64) * sizeof(uint32_t)));
        W->vla_zero_generations =
            static_cast<uint32_t *>(codegen_memory_reserve(
                (static_cast<size_t>(c->nsym) + 64) * sizeof(uint32_t)));
        W->vla_generations = static_cast<uint32_t *>(codegen_memory_reserve(
            (static_cast<size_t>(c->nnode) + 64) * sizeof(uint32_t)));
        W->vla_instances = static_cast<uint32_t *>(codegen_memory_reserve(
            (static_cast<size_t>(c->nnode) + 64) * sizeof(uint32_t)));
        W->vla_offsets = static_cast<int64_t *>(codegen_memory_reserve(
            (static_cast<size_t>(c->nnode) + 64) * sizeof(int64_t)));
    }
    return W;
}

VPRIV void WALK_LOWER(ecx_free)(codegen_context *e);

/* the walker's and the lowering's state of this ecx, given back (the TU is done) */
template <class Target> static void walk_context_free_t(codegen_context *e)
{
    cc::Context *c = e->compile_context;
    walk_state *W = e->walk_state;

    Target::op_ecx_free(e);
    if (!W)
        return;
    if (W->symbol_generations) {
        munmap(W->symbol_generations,
               (static_cast<size_t>(c->nsym) + 64) * sizeof(uint32_t));
        munmap(W->symbol_freed_generations,
               (static_cast<size_t>(c->nsym) + 64) * sizeof(uint32_t));
        munmap(W->symbol_offsets,
               (static_cast<size_t>(c->nsym) + 64) * sizeof(int64_t));
        munmap(W->label_generations,
               (static_cast<size_t>(c->nlabel) + 64) * sizeof(uint32_t));
        munmap(W->user_labels,
               (static_cast<size_t>(c->nlabel) + 64) * sizeof(uint32_t));
        munmap(W->case_generations,
               (static_cast<size_t>(c->nnode) + 64) * sizeof(uint32_t));
        munmap(W->case_labels,
               (static_cast<size_t>(c->nnode) + 64) * sizeof(uint32_t));
        munmap(W->constant_generations,
               (static_cast<size_t>(c->nsym) + 64) * sizeof(uint32_t));
        munmap(W->constant_values,
               (static_cast<size_t>(c->nsym) + 64) * sizeof(codegen_value));
        munmap(W->constant_p_generations,
               (static_cast<size_t>(c->nsym) + 64) * sizeof(uint32_t));
        munmap(W->label_instances,
               (static_cast<size_t>(c->nlabel) + 64) * sizeof(uint32_t));
        munmap(W->case_instances,
               (static_cast<size_t>(c->nnode) + 64) * sizeof(uint32_t));
        munmap(W->cleanup_symbol_nodes,
               (static_cast<size_t>(c->nsym) + 64) * sizeof(uint32_t));
        munmap(W->cleanup_symbol_generations,
               (static_cast<size_t>(c->nsym) + 64) * sizeof(uint32_t));
        munmap(W->label_cleanup_nodes,
               (static_cast<size_t>(c->nlabel) + 64) * sizeof(uint32_t));
        munmap(W->label_cleanup_generations,
               (static_cast<size_t>(c->nlabel) + 64) * sizeof(uint32_t));
        munmap(W->vla_zero_generations,
               (static_cast<size_t>(c->nsym) + 64) * sizeof(uint32_t));
        munmap(W->vla_generations,
               (static_cast<size_t>(c->nnode) + 64) * sizeof(uint32_t));
        munmap(W->vla_instances,
               (static_cast<size_t>(c->nnode) + 64) * sizeof(uint32_t));
        munmap(W->vla_offsets,
               (static_cast<size_t>(c->nnode) + 64) * sizeof(int64_t));
    }
    munmap(W->cases, WALK_CASE_MAX * sizeof(walk_case));
    free(W->cleanups);
    free(W->cleanup_nodes);
    free(W);
    e->walk_state = nullptr;
}

/* a temporary frame slot: from the free ranges when one fits, else new */
template <class Target>
int64_t walk_slot_temporary_t(codegen_context *e, uint64_t size, uint32_t align)
{
    walk_state *W = e->walk_state;
    int64_t o;

    if (!W->statement_depth || size > UINT32_MAX)
        return walk_slot_permanent_t<Target>(e, size, align);
    if (align < 1)
        align = 1;
    if (codegen::walk_slot_free_take(W, size, align, &o))
        Target::op_slot(e, o, size, align, WALK_SLOT_TEMPORARY);
    else
        o = walk_slot_permanent_kind_t<Target>(e, size, align,
                                               WALK_SLOT_TEMPORARY);
    if (W->temporary_slot_in_use_count < WALK_TEMPORARY_SLOT_MAX)
        W->temporary_slots_in_use[W->temporary_slot_in_use_count++] =
            VCC_LITERAL(struct walk_temporary_slot, o, (uint32_t)size, align);
    return o;
}

/* a frame slot of size bytes for the whole function: its offset from the frame base (negative) */
template <class Target>
int64_t walk_slot_permanent_t(codegen_context *e, uint64_t size, uint32_t align)
{
    return walk_slot_permanent_kind_t<Target>(e, size, align,
                                              WALK_SLOT_FUNCTION);
}

template <class Target>
int64_t walk_slot_permanent_kind_t(codegen_context *e, uint64_t size,
                                   uint32_t align, int kind)
{
    walk_state *W = e->walk_state;
    int64_t o;

    if (align < 1)
        align = 1;
    /* Reserve alignment rounding and the prologue's final 16-byte rounding
	   before adding, so even malformed enormous objects cannot overflow. */
    uint64_t limit = (uint64_t)INT64_MAX - align - 15;
    if (static_cast<uint64_t>(W->frame_offset) > limit ||
        size > limit - static_cast<uint64_t>(W->frame_offset))
        codegen_fatal_report(e, e->current_location, "x86-64: frame too large");
    o = W->frame_offset + static_cast<int64_t>(size);
    o = (o + align - 1) & ~static_cast<int64_t>(align - 1);
    W->frame_offset = o;
    if (align > W->frame_alignment)
        W->frame_alignment = align;
    Target::op_slot(e, -static_cast<int64_t>(o), size, align, kind);
    return -static_cast<int64_t>(o);
}

template <class Target> uint32_t walk_label_new_t(codegen_context *e)
{
    return ++e->walk_state->label_count;
}

/* the label at `i` of a table the walker keeps across functions: a new one the first time this
   function (generation) and this inlined instance asks for it */
template <class Target>
static uint32_t walk_label_slot_get_t(codegen_context *e, uint32_t *generations,
                                      uint32_t *instances, uint32_t *labels,
                                      uint32_t i)
{
    walk_state *W = e->walk_state;

    if (generations[i] != W->generation || instances[i] != W->instance) {
        generations[i] = W->generation;
        instances[i] = W->instance;
        labels[i] = walk_label_new_t<Target>(e);
    }
    return labels[i];
}

template <class Target>
static uint32_t walk_user_label_find_t(codegen_context *e, uint32_t l)
{
    walk_state *W = e->walk_state;

    return walk_label_slot_get_t<Target>(e, W->label_generations,
                                         W->label_instances, W->user_labels, l);
}

template <class Target>
static uint32_t walk_case_label_get_t(codegen_context *e, uint32_t n)
{
    walk_state *W = e->walk_state;

    return walk_label_slot_get_t<Target>(e, W->case_generations,
                                         W->case_instances, W->case_labels, n);
}

/* ---------------- initializers ---------------- */

template <class Target>
static bool walk_initializer_is_zero_t(cc::Context *c, uint32_t v)
{
    const cc::node *x = N(v);

    if (!v || x->op == cc::AST_NODE_ZERO)
        return true;
    if (x->op == cc::AST_NODE_NUMBER)
        return c->ipool[x->a] == 0;
    if (x->op == cc::AST_NODE_CAST &&
        (x->aux == cc::AST_CAST_INTEGER || x->aux == cc::AST_CAST_NOP ||
         x->aux == cc::AST_CAST_NULL_POINTER ||
         x->aux == cc::AST_CAST_INTEGER_TO_POINTER))
        return x->aux == cc::AST_CAST_NULL_POINTER ||
               walk_initializer_is_zero_t<Target>(c, x->a);
    return false;
}

/* the address of d (a frame slot or a symbol) in a new temporary */
template <class Target>
static int walk_lvalue_address_get_t(codegen_context *e,
                                     const codegen_lvalue *d)
{
    if (d->kind == CODEGEN_LVALUE_REGISTER)
        codegen_fatal_report(
            e, e->current_location,
            "internal error: an initializer through a register");
    return Target::op_laddr(e, d);
}

/* the elements of init stored into the (already zeroed) object at d */
template <class Target>
static void
walk_initializer_elements_store_t(codegen_context *e, const codegen_lvalue *d,
                                  cc::ast_qualified_type ty, uint32_t init)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(init);

    if (!init || x->op == cc::AST_NODE_ZERO)
        return;
    if (x->op == cc::AST_NODE_INITIALIZER) {
        const uint32_t *v = &c->lists[x->b];

        if (x->aux == 1) {
            cc::ast_qualified_type et = T(c, ty)->base;
            uint64_t es = codegen_type_size(c, et);

            for (uint32_t i = 0; i < x->c; i++) {
                uint32_t lo = v[3 * i], hi = v[3 * i + 1], vi = v[3 * i + 2];

                for (uint64_t k = lo; k <= hi; k++) {
                    codegen_lvalue el = *d;

                    if (codegen_type_is_bool_vector(c, ty)) {
                        el.offset += static_cast<int64_t>(k / 8);
                        el.is_bitfield = 1, el.width = 1, el.bit_offset = k % 8;
                        walk_bitfield_initialize_t<Target>(e, &el, et, vi);
                        continue;
                    }
                    el.offset += static_cast<int64_t>(k * es);
                    walk_initializer_elements_store_t<Target>(e, &el, et, vi);
                }
            }
            return;
        }
        {
            const cc::tag *r = &c->tags[T(c, ty)->aux];

            for (uint32_t i = 0; i < x->c && i < r->nfield; i++) {
                const cc::field *f = &r->f[i];
                codegen_lvalue el = *d;

                if ((x->aux == 2 && i != x->a) || !v[i])
                    continue;
                el.offset += static_cast<int64_t>(f->off / 8);
                if (f->bitfield) {
                    if (walk_initializer_is_zero_t<Target>(c, v[i]))
                        continue;
                    el.is_bitfield = 1;
                    el.bit_offset = static_cast<uint16_t>(f->off % 8);
                    el.width = f->width;
                    el.is_signed = codegen_type_is_signed(c, f->ty);
                    el.record_offset = d->offset;
                    el.record_size = r->size;
                    walk_bitfield_initialize_t<Target>(e, &el, f->ty, v[i]);
                    continue;
                }
                walk_initializer_elements_store_t<Target>(e, &el, f->ty, v[i]);
            }
        }
        return;
    }
    if (x->op == cc::AST_NODE_STRING && codegen_type_is_array(c, ty)) {
        /* the literal's bytes (up to the array's size; the rest is zero) */
        const cstr *s = &c->strs[x->a];
        uint64_t n = static_cast<uint64_t>(s->n) * s->esz,
                 cap = codegen_type_size(c, ty);
        codegen_lvalue src = {.kind = CODEGEN_LVALUE_SYMBOL,
                              .align = s->esz,
                              .reference = CODEGEN_REFERENCE_MAKE(
                                  CODEGEN_REFERENCE_STRING, x->a)};
        int rd, rs;

        if (n > cap)
            n = cap;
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
        codegen_value v = walk_value_emit_t<Target>(e, init);
        int rs = walk_value_to_register_t<Target>(e, &v),
            rd = walk_lvalue_address_get_t<Target>(e, d);

        uint64_t bytes = codegen_type_size(c, ty);
        if (codegen_type_is_record(c, ty) &&
            (T(c, ty)->flags & cc::AST_TYPE_FLAG_ATOMIC)) {
            /* Initialization is not a concurrent store; copy only the source
			   payload and initialize any padding added by _Atomic. */
            Target::op_zero(e, rd, bytes);
            bytes = codegen_type_size(c, AST_QUALIFIED_TYPE(T(c, ty)->n, 0));
        }
        if (codegen_type_is_vector(c, ty))
            e->copied_vector = ty;
        Target::op_copy(e, rd, rs, bytes);
        e->copied_vector = 0;
        Target::op_tfree(e, rs);
        Target::op_tfree(e, rd);
        return;
    }
    {
        codegen_value v = walk_value_emit_t<Target>(e, init);
        int r = walk_value_to_register_t<Target>(e, &v);

        Target::op_store(e, r, d, walk_type_size_t<Target>(c, ty));
        Target::op_tfree(e, r);
    }
}

template <class Target>
void walk_initializer_emit_t(codegen_context *e, const codegen_lvalue *d,
                             cc::ast_qualified_type t, uint32_t init)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(init);
    int vol =
        (AST_QUALIFIED_TYPE_QUALIFIERS(t) & cc::AST_QUALIFIER_VOLATILE) != 0;

    if (!init)
        return;
    if (x->op == cc::AST_NODE_INITIALIZER || x->op == cc::AST_NODE_ZERO ||
        (x->op == cc::AST_NODE_STRING && codegen_type_is_array(c, t))) {
        int rd = walk_lvalue_address_get_t<Target>(e, d);

        Target::op_zero(e, rd, codegen_type_size(c, t));
        Target::op_tfree(e, rd);
        e->volatile_untag_depth +=
            vol; /* (a volatile object's initializing stores are volatile accesses too) */
        walk_initializer_elements_store_t<Target>(e, d, t, init);
        e->volatile_untag_depth -= vol;
        return;
    }
    if (walk_type_is_in_memory_t<Target>(e, t)) {
        e->volatile_untag_depth += vol;
        walk_initializer_elements_store_t<Target>(
            e, d, t, init); /* another object's bytes */
        e->volatile_untag_depth -= vol;
        return;
    }
    {
        /* a scalar: stored whatever its value (the object was not zeroed) */
        codegen_value v = walk_value_emit_t<Target>(e, init);
        int r = walk_value_to_register_t<Target>(e, &v);

        e->volatile_untag_depth += vol;
        Target::op_store(e, r, d, walk_type_size_t<Target>(c, t));
        e->volatile_untag_depth -= vol;
        Target::op_tfree(e, r);
    }
}

/* ---------------- declarations ---------------- */

/* fn(v) of a function taking one pointer, v the 8 bytes in frame slot `slot` (a cleanup, _Unwind_Resume) */
template <class Target>
static void walk_call_slot_argument_t(codegen_context *e, uint32_t fn,
                                      int64_t slot)
{
    cc::Context *c = e->compile_context;
    walk_argument a;
    codegen_value r;

    em_abi(e, c->syms[fn].ty);
    Target::op_classify(e, e->compile_context->t_size, &a, false);
    a.slot = slot;
    codegen_reference_note(
        e, CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_SYMBOL, fn));
    e->has_calls = true;
    em_abi(e, c->syms[fn].ty);
    r = Target::op_call(e, CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_SYMBOL, fn),
                        nullptr, &a, 1, false, nullptr,
                        codegen_type_primitive(cc::AST_TYPE_VOID));
    walk_value_free_t<Target>(e, &r);
}

/* cleanup(f) variable s: f(&s) */
template <class Target>
static void walk_cleanup_call_t(codegen_context *e, uint32_t s)
{
    cc::Context *c = e->compile_context;
    uint32_t fn;

    if (codegen_symbol_attributes(c, s)->catch_count)
        return; /* (a catch scope: nothing to run when its block is left) */
    fn = codegen_symbol_canonical(c, codegen_symbol_attributes(c, s)->cleanup);
    codegen_lvalue l = {.kind = CODEGEN_LVALUE_FRAME,
                        .align = 8,
                        .offset = walk_local_slot_t<Target>(e, s)};
    int64_t slot = walk_slot_temporary_t<Target>(e, 8, 8);
    int ra = Target::op_laddr(e, &l);
    codegen_lvalue d = {
        .kind = CODEGEN_LVALUE_FRAME, .align = 8, .offset = slot};

    Target::op_store(e, ra, &d, 8);
    Target::op_tfree(e, ra);
    walk_call_slot_argument_t<Target>(e, fn, slot);
}

/* cleanup(f) variables: f(&var), innermost first, down to depth `to` (the stack stays) */
template <class Target> void walk_cleanups_run_t(codegen_context *e, int to)
{
    walk_state *W = e->walk_state;

    for (int i = W->cleanup_count; i-- > to;) {
        int old = W->eh_cleanup_limit;

        W->eh_cleanup_limit = i;
        walk_cleanup_call_t<Target>(e, W->cleanups[i]);
        W->eh_cleanup_limit = old;
    }
}

/* exceptions: what a call made now unwinds into: 0 nothing (no cleanup live; _Unwind_Resume in a
   pad), UINT32_MAX the terminate pad (a cleanup's call in a landing pad), else the node of the
   innermost live cleanup (a cleanup running on the normal path covers only the ones below it) */
template <class Target> static uint32_t walk_eh_call_node_t(codegen_context *e)
{
    walk_state *W = e->walk_state;
    int live = W->cleanup_count;

    if (!W->eh_fn)
        return 0;
    if (W->eh_in_pads == 2)
        return UINT32_MAX;
    if (W->eh_in_pads)
        return 0;
    if (W->eh_cleanup_limit < live)
        live = W->eh_cleanup_limit;
    if (!live)
        return 0;
    return W->cleanup_symbol_nodes[W->cleanups[live - 1]];
}

/*
 * VIR at -O0: a local stored where declared (debug info sees it) whose every
 * write stores its initializer's constant reads as that constant, so a branch
 * it decides folds as the direct emitter's record clean-ups fold it (the
 * kernel's WARN_ON_ONCE(!IS_ENABLED(...)): the dead call must not link).
 */
namespace codegen
{
template <class Target>
static void walk_constant_local_bind_t(codegen_context *e, uint32_t s,
                                       uint32_t init)
{
    cc::Context *c = e->compile_context;
    const cc::sym *y = &c->syms[s];
    uint8_t f = e->unit->symbol_flags[s];
    cc::Value cv;

    if ((f & (CODEGEN_SYMBOL_WRITTEN | CODEGEN_SYMBOL_CONSTANT_MULTIPLE)) ||
        !codegen_type_is_integer(c, y->ty) ||
        walk_type_is_wide_t<Target>(c, y->ty) ||
        (AST_QUALIFIED_TYPE_QUALIFIERS(y->ty) & cc::AST_QUALIFIER_VOLATILE) ||
        (T(c, y->ty)->flags & cc::AST_TYPE_FLAG_ATOMIC) ||
        (y->flags & cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN) ||
        y->sc == cc::AST_STORAGE_REGISTER ||
        codegen_symbol_attributes(c, s)->cleanup ||
        codegen_expression_has_side_effects(c, init) ||
        !cc::eval(c, init, &cv) || cv.kind != cc::CC_VALUE_INTEGER)
        return;
    cv.i = codegen_integer_truncate(c, cv.i, y->ty);
    if ((f & CODEGEN_SYMBOL_CONSTANT_WRITTEN) &&
        e->unit->constant_written_values[s] != cv.i)
        return;
    e->walk_state->constant_generations[s] = e->walk_state->generation;
    e->walk_state->constant_values[s] = codegen_value_constant(cv.i);
}
} // namespace codegen

template <class Target>
static void walk_declaration_emit_t(codegen_context *e, const cc::node *x)
{
    cc::Context *c = e->compile_context;
    uint32_t s = x->a;
    const cc::sym *y = &c->syms[s];

    walk_array_elements_clear_t<Target>(e, s);

    if (!x->aux && unlikely(codegen_type_is_variably_modified(c, y->ty)))
        walk_vla_sizes_evaluate_t<Target>(e, y->ty, false);
    if (y->kind != cc::AST_SYMBOL_VARIABLE || y->sc == cc::AST_STORAGE_STATIC ||
        y->sc == cc::AST_STORAGE_EXTERN || y->sc == cc::AST_STORAGE_TYPEDEF)
        return;
    if (T(c, y->ty)->flags & cc::AST_TYPE_FLAG_VLA) {
        walk_vla_declare_t<Target>(e, s, x->b != 0);
        return;
    }
    {
        uint32_t selected;
        if (e->walk_state->inline_call) {
            selected = e->walk_state->inline_call->function;
        } else {
            selected = e->walk_state->function_symbol;
        }
        unsigned recipe = em_unused_init(e, x, selected, 64);

        if (recipe != EM_UNUSED_KEEP) {
            if (recipe == EM_UNUSED_EVAL) {
                codegen_value v = walk_value_emit_t<Target>(e, x->b);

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
          (CODEGEN_SYMBOL_WRITTEN | CODEGEN_SYMBOL_CONSTANT_WRITTEN |
           CODEGEN_SYMBOL_CONSTANT_MULTIPLE)) &&
        !e->unit->local_needs_memory[s] &&
        !(AST_QUALIFIED_TYPE_QUALIFIERS(y->ty) & cc::AST_QUALIFIER_VOLATILE) &&
        !(T(c, y->ty)->flags & cc::AST_TYPE_FLAG_ATOMIC) &&
        !(y->flags & cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN) &&
        y->sc != cc::AST_STORAGE_REGISTER &&
        !codegen_symbol_attributes(c, s)->cleanup) {
        e->walk_state->constant_generations[s] = e->walk_state->generation;
        e->walk_state->constant_values[s] = codegen_value_constant(0);
        return;
    }
    if (e->unit->options->opt && x->b &&
        !codegen_expression_has_side_effects(c, x->b) &&
        !codegen_symbol_attributes(c, s)->cleanup) {
        /* A side-effect-free constant initializer for a local never written. */
        cc::Value cv;
        uint8_t f = e->unit->symbol_flags[s];

        if (!(f &
              (CODEGEN_SYMBOL_WRITTEN | CODEGEN_SYMBOL_CONSTANT_MULTIPLE)) &&
            !(AST_QUALIFIED_TYPE_QUALIFIERS(y->ty) &
              cc::AST_QUALIFIER_VOLATILE) &&
            y->sc != cc::AST_STORAGE_REGISTER &&
            (codegen_type_is_integer(c, y->ty) ||
             codegen_type_is_pointer(c, y->ty)) &&
            !walk_type_is_in_memory_t<Target>(e, y->ty) &&
            cc::eval(c, x->b, &cv) && cv.kind == cc::CC_VALUE_INTEGER &&
            (!(f & CODEGEN_SYMBOL_CONSTANT_WRITTEN) ||
             (codegen_type_is_integer(c, y->ty) &&
              e->unit->constant_written_values[s] ==
                  codegen_integer_truncate(c, cv.i, y->ty)))) {
            /* (CODEGEN_SYMBOL_CONSTANT_WRITTEN: every assignment stores this same constant, as set_uncached = IS_ENABLED(...)) */
            e->walk_state->constant_generations[s] = e->walk_state->generation;
            e->walk_state->constant_values[s] = codegen_value_constant(
                codegen_integer_truncate(c, cv.i, y->ty));
            return;
        }
    }
    e->walk_state->constant_p_generations[s] = 0;
    if (x->b && !(y->flags & cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN) &&
        !(e->unit->symbol_flags[s] &
          (CODEGEN_SYMBOL_WRITTEN | CODEGEN_SYMBOL_CONSTANT_WRITTEN)) &&
        codegen_type_is_vector(c, y->ty)) {
        uint32_t vec_init = x->b;
        while (vec_init && (N(vec_init)->op == cc::AST_NODE_CAST ||
                            N(vec_init)->op == cc::AST_NODE_COMPOUND_LITERAL))
            vec_init = N(vec_init)->a;
        if (vec_init && N(vec_init)->op == cc::AST_NODE_INITIALIZER &&
            N(vec_init)->c > 0) {
            const cc::node *in = N(vec_init);
            const uint32_t *items = &c->lists[in->b];
            uint64_t covered = 0;
            bool ok = true;
            if (in->aux == 1) {
                for (uint32_t ti = 0; ti < in->c; ti++) {
                    uint32_t lo = items[ti * 3], hi = items[ti * 3 + 1],
                             val = items[ti * 3 + 2];
                    cc::Value v;
                    if (!cc::eval(c, val, &v) ||
                        v.kind != cc::CC_VALUE_INTEGER || v.i != -1) {
                        ok = false;
                        break;
                    }
                    covered += static_cast<uint64_t>(hi - lo + 1);
                }
            } else {
                for (uint32_t ti = 0; ti < in->c; ti++) {
                    cc::Value v;
                    if (!cc::eval(c, items[ti], &v) ||
                        v.kind != cc::CC_VALUE_INTEGER || v.i != -1) {
                        ok = false;
                        break;
                    }
                    covered++;
                }
            }
            uint64_t elem_size = codegen_type_size(c, T(c, y->ty)->base);
            if (ok && elem_size &&
                covered * elem_size >= codegen_type_size(c, y->ty))
                e->walk_state->last_all_ones_vector_sym = s;
        }
    }
    if (e->unit->options->opt && x->b &&
        !(e->unit->symbol_flags[s] &
          (CODEGEN_SYMBOL_WRITTEN | CODEGEN_SYMBOL_CONSTANT_WRITTEN |
           CODEGEN_SYMBOL_CONSTANT_MULTIPLE)) &&
        !e->unit->local_needs_memory[s] &&
        !(AST_QUALIFIED_TYPE_QUALIFIERS(y->ty) & cc::AST_QUALIFIER_VOLATILE) &&
        !(T(c, y->ty)->flags & cc::AST_TYPE_FLAG_ATOMIC) &&
        !(y->flags & cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN) &&
        y->sc != cc::AST_STORAGE_REGISTER &&
        !codegen_symbol_attributes(c, s)->cleanup &&
        !walk_type_is_in_memory_t<Target>(e, y->ty) &&
        !walk_type_is_wide_t<Target>(c, y->ty) &&
        !walk_type_is_wide_t<Target>(c, N(x->b)->ty) &&
        /* (an integer from an integer, or a float from an integer's conversion: a float's own value, a
           bit cast, takes the general path) */
        ((codegen_type_is_integer(c, y->ty) &&
          codegen_type_is_integer(c, N(x->b)->ty)) ||
         (codegen_type_is_float(c, y->ty) && N(x->b)->op == cc::AST_NODE_CAST &&
          N(x->b)->aux == cc::AST_CAST_INTEGER_TO_FLOAT &&
          codegen_type_is_integer(c, N(N(x->b)->a)->ty))) &&
        KIND(c, N(x->b)->ty) != cc::AST_TYPE_BOOL &&
        KIND(c, y->ty) != cc::AST_TYPE_BOOL) {
        /* a local never written: its initializer generated first; a constant (a call inlined to one, int k =
           move(2)) is the local's value, stored nowhere, and a float's (float a = move(1)) is known constant */
        uint32_t init = x->b;

        if (codegen_type_is_float(c, y->ty) &&
            N(init)->op == cc::AST_NODE_CAST &&
            N(init)->aux == cc::AST_CAST_INTEGER_TO_FLOAT &&
            codegen_type_is_integer(c, N(N(init)->a)->ty) &&
            !walk_type_is_wide_t<Target>(c, N(N(init)->a)->ty) &&
            KIND(c, N(N(init)->a)->ty) != cc::AST_TYPE_BOOL)
            init =
                N(init)
                    ->a; /* (float a = move(1): the integer converted, its constant seen) */
        codegen_value v = walk_value_emit_t<Target>(e, init);

        if (v.kind == CODEGEN_VALUE_CONSTANT) {
            if (codegen_type_is_integer(c, y->ty)) {
                codegen_value k =
                    walk_value_convert_t<Target>(e, v, N(init)->ty, y->ty);

                if (k.kind == CODEGEN_VALUE_CONSTANT) {
                    e->walk_state->constant_generations[s] =
                        e->walk_state->generation;
                    e->walk_state->constant_values[s] = k;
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
            codegen_lvalue l = {.kind = CODEGEN_LVALUE_FRAME,
                                .align = codegen_symbol_alignment(c, s)};
            codegen_value cv =
                walk_value_convert_t<Target>(e, v, N(init)->ty, y->ty);

            if (!Target::op_local(e, s, &l))
                l.offset = walk_local_slot_t<Target>(e, s);
            walk_lvalue_store_t<Target>(e, &l, y->ty, &cv);
        }
        return;
    }
    {
        codegen_lvalue l = {.kind = CODEGEN_LVALUE_FRAME,
                            .align = codegen_symbol_alignment(c, s)};

        if (!Target::op_local(e, s, &l))
            l.offset = walk_local_slot_t<Target>(e, s);
        if (!x->b && e->unit->options->autozero &&
            codegen_type_size(c, y->ty) &&
            !(y->sc == cc::AST_STORAGE_REGISTER &&
              codegen_symbol_attributes(c, s)->asmname)) {
            /* -ftrivial-auto-var-init=zero: a local without an initializer starts as zeros
			   (a scalar by a store: it may live in a register) */
            if (walk_type_is_in_memory_t<Target>(e, y->ty) ||
                codegen_type_is_array(c, y->ty)) {
                int rd = Target::op_laddr(e, &l);

                Target::op_zero(e, rd, codegen_type_size(c, y->ty));
                Target::op_tfree(e, rd);
            } else {
                codegen_value z = walk_value_convert_t<Target>(
                    e, codegen_value_constant(0),
                    codegen_type_primitive(cc::AST_TYPE_INT), y->ty);

                walk_lvalue_store_t<Target>(e, &l, y->ty, &z);
            }
        }
        if constexpr (Target::is_vir) {
            if (!x->b && !e->unit->options->autozero)
                Target::op_undecl(e, &l, codegen_type_size(c, y->ty));
        }
        walk_initializer_emit_t<Target>(e, &l, y->ty, x->b);
        if constexpr (Target::is_vir) {
            if (!e->unit->options->opt && x->b)
                codegen::walk_constant_local_bind_t<Target>(e, s, x->b);
        }
    }
    if (codegen_symbol_attributes(c, s)->cleanup) {
        walk_state *W = e->walk_state;

        VVECTOR_NEED(W->cleanups, W->cleanup_count, W->cleanup_capacity, 1);
        W->cleanups[W->cleanup_count++] = s;
    }
}

/*
 * The VLAs declared in the statements under n: their saved sp zeroed on
 * entry, so a declaration reached again (a goto back) frees the previous
 * instance first.  (One inside a statement expression is not seen: it is
 * not freed by a goto back.)
 */
template <class Target>
static void walk_vla_scan_t(codegen_context *e, uint32_t n, uint32_t *top)
{
    cc::Context *c = e->compile_context;
    walk_state *W = e->walk_state;
    const cc::node *x;

    if (!n)
        return;
    x = N(n);
    switch (x->op) {
    case cc::AST_NODE_DECLARATION: {
        const cc::sym *y = &c->syms[x->a];

        if (y->kind == cc::AST_SYMBOL_VARIABLE &&
            y->sc != cc::AST_STORAGE_TYPEDEF &&
            y->sc != cc::AST_STORAGE_STATIC &&
            y->sc != cc::AST_STORAGE_EXTERN &&
            (T(c, y->ty)->flags & cc::AST_TYPE_FLAG_VLA)) {
            codegen_lvalue l = {.kind = CODEGEN_LVALUE_FRAME,
                                .align = 8,
                                .offset =
                                    walk_local_slot_t<Target>(e, x->a) + 8};
            codegen_value z = codegen_value_constant(0);
            int r = Target::op_toreg(e, &z);

            Target::op_store(e, r, &l, 8);
            Target::op_tfree(e, r);
            W->vla_zero_generations[x->a] = W->generation;
        }
        if (y->kind == cc::AST_SYMBOL_VARIABLE &&
            codegen_symbol_attributes(c, x->a)->cleanup) {
            /* (every one: one left out would not be run by a goto or
               an unwind) */
            VVECTOR_NEED(W->cleanup_nodes, W->cleanup_node_count,
                         W->cleanup_node_capacity, 2);
            W->cleanup_node_count++;
            W->cleanup_nodes[W->cleanup_node_count].symbol = x->a;
            W->cleanup_nodes[W->cleanup_node_count].parent = *top;
            W->cleanup_symbol_nodes[x->a] = W->cleanup_node_count;
            W->cleanup_symbol_generations[x->a] = W->generation;
            *top =
                W->cleanup_node_count; /* in scope for the rest of the block */
        }
        return;
    }
    case cc::AST_NODE_BLOCK: {
        uint32_t t = *top;

        for (uint32_t i = 0; i < x->c; i++)
            walk_vla_scan_t<Target>(e, c->lists[x->b + i], &t);
        return;
    }
    case cc::AST_NODE_IF: {
        uint32_t t = *top, u = *top;

        walk_vla_scan_t<Target>(e, x->b, &t);
        walk_vla_scan_t<Target>(e, x->c, &u);
        return;
    }
    case cc::AST_NODE_WHILE:
    case cc::AST_NODE_DO:
    case cc::AST_NODE_SWITCH: {
        uint32_t t = *top;

        walk_vla_scan_t<Target>(e, x->b, &t);
        return;
    }
    case cc::AST_NODE_FOR: {
        uint32_t t = *top;

        /* a cleanup variable of the first clause is around the body's labels
		   (scoped_guard: the step's goto into the body runs no cleanup) */
        if (x->a && N(x->a)->op == cc::AST_NODE_BLOCK)
            for (uint32_t i = 0; i < N(x->a)->c; i++)
                walk_vla_scan_t<Target>(e, c->lists[N(x->a)->b + i], &t);
        else
            walk_vla_scan_t<Target>(e, x->a, &t);
        walk_vla_scan_t<Target>(e, c->lists[x->c + 1], &t);
        return;
    }
    case cc::AST_NODE_LABEL:
        W->label_cleanup_nodes[x->a] = *top;
        W->label_cleanup_generations[x->a] = W->generation;
        walk_vla_scan_t<Target>(e, x->c, top);
        return;
    case cc::AST_NODE_CASE:
    case cc::AST_NODE_DEFAULT:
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
bool walk_branch_entry_check_t(cc::Context *c, uint32_t n)
{
    if (!n)
        return false;
    const cc::node *x = N(n);
    switch (x->op) {
    case cc::AST_NODE_NONE:
    case cc::AST_NODE_NUMBER:
    case cc::AST_NODE_BITINT_NUMBER:
    case cc::AST_NODE_FLOAT_NUMBER:
    case cc::AST_NODE_STRING:
    case cc::AST_NODE_VARIABLE:
    case cc::AST_NODE_LABEL_ADDRESS:
    case cc::AST_NODE_ZERO:
    case cc::AST_NODE_GOTO:
    case cc::AST_NODE_BREAK:
    case cc::AST_NODE_CONTINUE:
        return false;
    case cc::AST_NODE_LABEL:
    case cc::AST_NODE_CASE:
    case cc::AST_NODE_DEFAULT:
        return true;
    case cc::AST_NODE_BLOCK:
    case cc::AST_NODE_BUILTIN:
        for (uint32_t i = 0; i < x->c; i++)
            if (walk_branch_entry_check_t<Target>(c, c->lists[x->b + i]))
                return true;
        return false;
    case cc::AST_NODE_CALL:
        if (walk_branch_entry_check_t<Target>(c, x->a))
            return true;
        for (uint32_t i = 0; i < x->c; i++)
            if (walk_branch_entry_check_t<Target>(c, c->lists[x->b + i]))
                return true;
        return false;
    case cc::AST_NODE_MEMBER:
    case cc::AST_NODE_UNARY:
    case cc::AST_NODE_ADDRESS:
    case cc::AST_NODE_DEREFERENCE:
    case cc::AST_NODE_PRE_INCREMENT:
    case cc::AST_NODE_PRE_DECREMENT:
    case cc::AST_NODE_POST_INCREMENT:
    case cc::AST_NODE_POST_DECREMENT:
    case cc::AST_NODE_STATEMENT_EXPRESSION:
    case cc::AST_NODE_VA_ARG:
    case cc::AST_NODE_EXPRESSION:
    case cc::AST_NODE_RETURN:
    case cc::AST_NODE_GOTO_INDIRECT:
        return walk_branch_entry_check_t<Target>(c, x->a);
    case cc::AST_NODE_CAST:
        return (T(c, x->ty)->flags & cc::AST_TYPE_FLAG_VLA) ||
               walk_branch_entry_check_t<Target>(c, x->a);
    case cc::AST_NODE_INDEX:
    case cc::AST_NODE_BINARY:
    case cc::AST_NODE_LOGICAL_AND:
    case cc::AST_NODE_LOGICAL_OR:
    case cc::AST_NODE_ASSIGN:
    case cc::AST_NODE_COMMA:
    case cc::AST_NODE_COMPLEX:
    case cc::AST_NODE_WHILE:
    case cc::AST_NODE_DO:
    case cc::AST_NODE_SWITCH:
        return walk_branch_entry_check_t<Target>(c, x->a) ||
               walk_branch_entry_check_t<Target>(c, x->b);
    case cc::AST_NODE_CONDITIONAL:
    case cc::AST_NODE_IF:
        return walk_branch_entry_check_t<Target>(c, x->a) ||
               walk_branch_entry_check_t<Target>(c, x->b) ||
               walk_branch_entry_check_t<Target>(c, x->c);
    case cc::AST_NODE_FOR:
        return walk_branch_entry_check_t<Target>(c, x->a) ||
               walk_branch_entry_check_t<Target>(c, x->b) ||
               walk_branch_entry_check_t<Target>(c, c->lists[x->c]) ||
               walk_branch_entry_check_t<Target>(c, c->lists[x->c + 1]);
    case cc::AST_NODE_ASM: {
        const ast_asm_statement *a = &c->asms[x->a];
        for (uint32_t i = 0; i < a->nout + a->nin; i++)
            if (walk_branch_entry_check_t<Target>(c, a->ops[i].expr))
                return true;
        return false;
    }
    case cc::AST_NODE_DECLARATION: {
        /* (a VLA or a cleanup variable needs its scope walked; else only its initializer) */
        const cc::sym *y = &c->syms[x->a];

        if (y->kind == cc::AST_SYMBOL_VARIABLE &&
            ((T(c, y->ty)->flags & cc::AST_TYPE_FLAG_VLA) ||
             codegen_symbol_attributes(c, x->a)->cleanup))
            return true;
        return y->kind == cc::AST_SYMBOL_VARIABLE &&
               y->sc != cc::AST_STORAGE_STATIC &&
               y->sc != cc::AST_STORAGE_EXTERN &&
               walk_branch_entry_check_t<Target>(c, x->b);
    }
    default:
        return true;
    }
}

/* ---------------- switch ---------------- */

template <class Target>
static void walk_cases_collect_t(codegen_context *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    walk_state *W = e->walk_state;
    const cc::node *x;

    if (!n)
        return;
    x = N(n);
    switch (x->op) {
    case cc::AST_NODE_CASE:
    case cc::AST_NODE_DEFAULT:
        if (W->case_count == WALK_CASE_MAX)
            codegen_fatal_report(e, x->loc, "too many case labels");
        W->cases[W->case_count++] = VCC_LITERAL(
            walk_case, x->op == cc::AST_NODE_CASE ? c->ipool[x->a] : 0,
            x->op == cc::AST_NODE_CASE ? c->ipool[x->b] : 0, n);
        walk_cases_collect_t<Target>(e, x->c);
        return;
    case cc::AST_NODE_BLOCK:
        for (uint32_t i = 0; i < x->c; i++)
            walk_cases_collect_t<Target>(e, c->lists[x->b + i]);
        return;
    case cc::AST_NODE_IF:
        walk_cases_collect_t<Target>(e, x->b);
        walk_cases_collect_t<Target>(e, x->c);
        return;
    case cc::AST_NODE_WHILE:
    case cc::AST_NODE_DO:
        walk_cases_collect_t<Target>(e, x->b);
        return;
    case cc::AST_NODE_FOR:
        walk_cases_collect_t<Target>(e, c->lists[x->c + 1]);
        return;
    case cc::AST_NODE_LABEL:
        walk_cases_collect_t<Target>(e, x->c);
        return;
    default:
        return;
    }
}

/* Every terminal dispatch jumps, so laying out the right subtree first does
 * not introduce a path into the left subtree or the source-order case body. */
template <class Target>
static void walk_switch_tree_emit_t(codegen_context *e,
                                    const em_switch_case *cases, uint32_t n,
                                    int r, int w, bool sg, uint32_t dflt)
{
    if (!n) {
        Target::op_jump(e, dflt);
        return;
    }
    uint32_t mid = n / 2;
    const em_switch_case *k = &cases[mid];
    codegen_value v = {.kind = CODEGEN_VALUE_REGISTER,
                       .register_number = static_cast<uint8_t>(r)};
    if (n == 1 && k->lo == k->hi) {
        Target::op_cmpbr(e, lex::LEX_TOKEN_EQUAL_EQUAL, w, sg, v,
                         codegen_value_constant(k->lo), k->target);
        Target::op_tkeep(e, r);
        Target::op_jump(e, dflt);
        return;
    }
    uint32_t left;
    if (mid) {
        left = walk_label_new_t<Target>(e);
    } else {
        left = dflt;
    }
    Target::op_cmpbr(e, lex::LEX_TOKEN_LESS, w, sg, v,
                     codegen_value_constant(k->lo), left);
    Target::op_tkeep(e, r);
    Target::op_cmpbr(e, lex::LEX_TOKEN_LESS_EQUAL, w, sg, v,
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
static void walk_switch_emit_t(codegen_context *e, uint32_t n)
{
    if (walker_switch_values<Target>(e, n))
        return;
    cc::Context *c = e->compile_context;
    walk_state *W = e->walk_state;
    const cc::node *x = N(n);
    cc::ast_qualified_type ct = N(x->a)->ty;
    int w;
    if (walk_type_size_t<Target>(c, ct) > 4) {
        w = 8;
    } else {
        w = 4;
    }
    bool sg = walk_type_is_signed_t<Target>(c, ct);
    uint32_t c0 = W->case_count, lbrk = walk_label_new_t<Target>(e),
             ldef = lbrk;
    codegen_value v;
    int r;

    if (!codegen_expression_has_side_effects(c, x->a) &&
        !walk_type_is_in_memory_t<Target>(e, ct) &&
        walk_expression_is_constant_t<Target>(e, x->a)) {
        /* a constant (switch (sizeof(x)) in the kernel's macros): only the selected case,
		   the others dead as clang -O2 drops them (their __bad_size() calls) */
        bool on0 = W->switch_is_constant;
        uint32_t sel0 = W->switch_selected_case, sel = 0;
        i128 k;

        v = walk_value_emit_t<Target>(e, x->a);
        if (v.kind == CODEGEN_VALUE_CONSTANT) {
            k = codegen_integer_truncate(c, v.integer, ct);
            walk_cases_collect_t<Target>(e, x->b);
            for (uint32_t i = c0; i < W->case_count && !sel; i++)
                if (N(W->cases[i].node)->op == cc::AST_NODE_CASE &&
                    W->cases[i].low <= k && k <= W->cases[i].high)
                    sel = W->cases[i].node;
            for (uint32_t i = c0; i < W->case_count && !sel; i++)
                if (N(W->cases[i].node)->op == cc::AST_NODE_DEFAULT)
                    sel = W->cases[i].node;
            W->case_count = c0;
            if (W->loop_count == WALK_LOOP_MAX)
                codegen_fatal_report(e, x->loc, "statements nested too deeply");
            W->loop[W->loop_count++] =
                VCC_LITERAL(walk_loop, lbrk, 0, W->cleanup_count);
            W->switch_is_constant = true, W->switch_selected_case = sel;
            Target::op_jump(
                e,
                sel ? walk_case_label_get_t<Target>(e, sel)
                    : lbrk); /* (a user label before it is no fall-through) */
            e->is_reachable = false;
            walk_statement_emit_t<Target>(e, x->b);
            W->switch_is_constant = on0, W->switch_selected_case = sel0;
            W->loop_count--;
            Target::op_label(e, lbrk);
            return;
        }
        walk_value_free_t<Target>(e, &v);
    }
    v = walk_value_emit_t<Target>(e, x->a);
    r = walk_value_to_register_t<Target>(e, &v);

    walk_cases_collect_t<Target>(e, x->b);
    uint32_t count = W->case_count - c0;
    bool bitset = false;
    if (count >= 4 && count <= 65 && e->unit->options->opt &&
        !e->unit->cleanups_disabled &&
        !walk_type_is_in_memory_t<Target>(e, ct) &&
        !codegen_type_is_bitint(c, ct)) {
        em_switch_bitset_recipe recipe;
        bitset = em_switch_bitset_plan(
            c, x->b, count, static_cast<unsigned>(w) * 8, sg, &recipe);
        if (bitset) {
            /* Discover the default only after the bounded proof succeeds. */
            for (uint32_t i = c0; i < W->case_count; i++)
                if (N(W->cases[i].node)->op == cc::AST_NODE_DEFAULT)
                    ldef = walk_case_label_get_t<Target>(e, W->cases[i].node);
            Target::op_switch_bitset(
                e, r, w, &recipe, walk_case_label_get_t<Target>(e, recipe.node),
                ldef);
        }
    }
    bool table = false;
    if (!bitset && e->unit->options->opt >= 1 && !e->unit->cleanups_disabled &&
        !c->o->no_jump_tables && !walk_type_is_in_memory_t<Target>(e, ct) &&
        !codegen_type_is_bitint(c, ct) && count >= 4) {
        uint32_t nc = 0;
        for (uint32_t i = c0; i < W->case_count; i++)
            nc += N(W->cases[i].node)->op != cc::AST_NODE_DEFAULT;
        em_switch_case *cases = static_cast<em_switch_case *>(
            nc >= 4 ? malloc(nc * sizeof *cases) : nullptr);
        uint32_t j = 0;
        bool ranges = false;
        for (uint32_t i = c0; cases && i < W->case_count; i++) {
            walk_case *k = &W->cases[i];
            uint32_t l = walk_case_label_get_t<Target>(e, k->node);
            if (N(k->node)->op == cc::AST_NODE_DEFAULT)
                ldef = l;
            else {
                cases[j++] = VCC_LITERAL(em_switch_case, k->low, k->high, l);
                ranges |= k->low != k->high;
            }
        }
        if (cases &&
            em_switch_prepare(cases, j, static_cast<unsigned>(w) * 8, sg) &&
            em_switch_strategy(j, cases[0].lo, cases[j - 1].hi, ranges, true) ==
                EM_SWITCH_TABLE) {
            if (e->is_reachable)
                Target::op_switch_table(e, r, w, cases, j, ldef);
            table = true;
        }
        free(cases);
    }
    if (e->unit->options->opt && !e->unit->cleanups_disabled && count >= 8)
        for (uint32_t i = c0; i < W->case_count; i++)
            count -= N(W->cases[i].node)->op == cc::AST_NODE_DEFAULT;
    bool tree =
        !bitset && !table && e->unit->options->opt >= 1 &&
        !e->unit->cleanups_disabled &&
        em_switch_strategy(count, 0, 0, false, false) == EM_SWITCH_TREE &&
        !walk_type_is_in_memory_t<Target>(e, ct);
    if (tree) {
        em_switch_case *cases =
            static_cast<em_switch_case *>(malloc(count * sizeof *cases));
        uint32_t j = 0;
        for (uint32_t i = c0; cases && i < W->case_count; i++) {
            walk_case *k = &W->cases[i];
            uint32_t l = walk_case_label_get_t<Target>(e, k->node);
            if (N(k->node)->op == cc::AST_NODE_DEFAULT)
                ldef = l;
            else
                cases[j++] = VCC_LITERAL(em_switch_case, k->low, k->high, l);
        }
        /* A default label is not a comparison. */
        tree = cases &&
               em_switch_prepare(cases, j, static_cast<unsigned>(w) * 8, sg);
        if (tree)
            walk_switch_tree_emit_t<Target>(e, cases, j, r, w, sg, ldef);
        free(cases);
    }
    for (uint32_t i = c0; !tree && !bitset && !table && i < W->case_count;
         i++) {
        walk_case *k = &W->cases[i];
        uint32_t l = walk_case_label_get_t<Target>(e, k->node);

        if (N(k->node)->op == cc::AST_NODE_DEFAULT) {
            ldef = l;
            continue;
        }
        if (walk_type_is_in_memory_t<Target>(e, ct)) {
            /* __int128: each test a 0/1 value (the value is an object, r its address) */
            codegen_value t =
                codegen_type_is_bitint_big(c, ct)
                    ? Target::op_bigcmp(
                          e,
                          k->low == k->high ? lex::LEX_TOKEN_EQUAL_EQUAL
                                            : lex::LEX_TOKEN_GREATER_EQUAL,
                          ct,
                          VCC_LITERAL(codegen_value,
                                      .kind = CODEGEN_VALUE_REGISTER,
                                      .register_number = (uint8_t)r),
                          codegen_value_constant(k->low))
                    : Target::op_wcmp(
                          e,
                          k->low == k->high ? lex::LEX_TOKEN_EQUAL_EQUAL
                                            : lex::LEX_TOKEN_GREATER_EQUAL,
                          sg,
                          VCC_LITERAL(codegen_value,
                                      .kind = CODEGEN_VALUE_REGISTER,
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
                          e, lex::LEX_TOKEN_LESS_EQUAL, ct,
                          VCC_LITERAL(codegen_value,
                                      .kind = CODEGEN_VALUE_REGISTER,
                                      .register_number = (uint8_t)r),
                          codegen_value_constant(k->high))
                    : Target::op_wcmp(
                          e, lex::LEX_TOKEN_LESS_EQUAL, sg,
                          VCC_LITERAL(codegen_value,
                                      .kind = CODEGEN_VALUE_REGISTER,
                                      .register_number = (uint8_t)r),
                          codegen_value_constant(k->high));
            Target::op_tkeep(e, r);
            Target::op_brz(e, t, 4, true, l);
            walk_label_place_t<Target>(e, skip);
        } else if (k->low == k->high) {
            Target::op_cmpbr(e, lex::LEX_TOKEN_EQUAL_EQUAL, w, sg,
                             VCC_LITERAL(codegen_value,
                                         .kind = CODEGEN_VALUE_REGISTER,
                                         .register_number = (uint8_t)r),
                             codegen_value_constant(k->low), l);
            Target::op_tkeep(e, r);
        } else {
            /* lo <= v <= hi */
            uint32_t skip = walk_label_new_t<Target>(e);

            Target::op_cmpbr(e, lex::LEX_TOKEN_LESS, w, sg,
                             VCC_LITERAL(codegen_value,
                                         .kind = CODEGEN_VALUE_REGISTER,
                                         .register_number = (uint8_t)r),
                             codegen_value_constant(k->low), skip);
            Target::op_tkeep(e, r);
            Target::op_cmpbr(e, lex::LEX_TOKEN_LESS_EQUAL, w, sg,
                             VCC_LITERAL(codegen_value,
                                         .kind = CODEGEN_VALUE_REGISTER,
                                         .register_number = (uint8_t)r),
                             codegen_value_constant(k->high), l);
            Target::op_tkeep(e, r);
            walk_label_place_t<Target>(e, skip);
        }
    }
    W->case_count = c0;
    Target::op_tfree(e, r);
    if (!tree && !bitset && !table)
        Target::op_jump(e, ldef);
    if (W->loop_count == WALK_LOOP_MAX)
        codegen_fatal_report(e, x->loc, "statements nested too deeply");
    W->loop[W->loop_count++] =
        VCC_LITERAL(walk_loop, lbrk, 0, W->cleanup_count);
    {
        bool on0 = W->switch_is_constant;

        W->switch_is_constant = false; /* (its cases are this switch's) */
        walk_statement_emit_t<Target>(e, x->b);
        W->switch_is_constant = on0;
    }
    W->loop_count--;
    walk_label_place_t<Target>(e, lbrk);
}

/* ---------------- statements ---------------- */

template <class Target>
static void walk_loop_push_t(codegen_context *e, uint32_t brk, uint32_t cont)
{
    walk_state *W = e->walk_state;

    if (W->loop_count == WALK_LOOP_MAX)
        codegen_fatal_report(e, e->current_location,
                             "statements nested too deeply");
    W->loop[W->loop_count++] =
        VCC_LITERAL(walk_loop, brk, cont, W->cleanup_count);
}

template <class Target>
static void walk_goto_emit_t(codegen_context *e, uint32_t label)
{
    walk_state *W = e->walk_state;

    if (W->cleanup_count) {
        /* the cleanups of the scopes left: those not around the target label */
        uint32_t t;
        if (W->label_cleanup_generations[label] == W->generation) {
            t = W->label_cleanup_nodes[label];
        } else {
            t = 0;
        }
        int k = W->cleanup_count;

        for (; k > 0; k--) {
            uint32_t s2 = W->cleanups[k - 1],
                     id = W->cleanup_symbol_generations[s2] == W->generation
                              ? W->cleanup_symbol_nodes[s2]
                              : 0,
                     a = t;

            while (a && a != id)
                a = W->cleanup_nodes[a].parent;
            if (id && a == id)
                break;
        }
        if (W->inline_call && k < W->inline_call->cleanup_base)
            k = W->inline_call->cleanup_base;
        walk_cleanups_run_t<Target>(e, k);
    }
    Target::op_jump(e, walk_user_label_find_t<Target>(e, label));
}

/* Entering a label in a discarded branch bypasses every preceding statement.
   Keep that suffix, including its normal fallthrough, without retaining dead
   calls before the first label. Unknown containers remain conservative. */
template <class Target>
static bool walk_statement_entries_emit_t(codegen_context *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    if (!walk_branch_entry_check_t<Target>(c, n))
        return false;
    const cc::node *x = N(n);
    if (x->op == cc::AST_NODE_BLOCK) {
        /* Declarations carry cleanup/VLA scope bookkeeping even when their
		   initialization is bypassed; retain the normal block traversal. */
        for (uint32_t i = 0; i < x->c; i++)
            if (N(c->lists[x->b + i])->op == cc::AST_NODE_DECLARATION) {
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
    if (x->op == cc::AST_NODE_IF &&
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
static void walk_constant_if_emit_t(codegen_context *e, const cc::node *x,
                                    bool truth)
{
    cc::Context *c = e->compile_context;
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

namespace codegen
{
/* A block's end: its locals are dead, their storage free for the objects
   of later blocks (whose scopes are disjoint from this one's).  VIR's slots
   rely on it too: a newer slot owns a range (SPEC-vir.md 6.8).  Not in an
   inline copy (its locals go back when the copy ends), nor in a function
   that calls setjmp (a longjmp may come back into a block left since).  The
   bindings stay: an exception's landing pad, emitted after the body, finds a
   cleanup variable's offset, and storage it shares is dead whenever the
   variable is live. */
template <class Target>
static void walk_block_locals_free_t(codegen_context *e, const cc::node *x)
{
    cc::Context *c = e->compile_context;
    walk_state *W = e->walk_state;

    if (W->inline_local_depth ||
        (e->unit->node_flags[c->syms[W->function_symbol].body] &
         CODEGEN_NODE_CALLS_SETJMP))
        return;
    for (uint32_t i = 0; i < x->c; i++) {
        const cc::node *d = N(c->lists[x->b + i]);
        uint32_t s = d->a;

        if (d->op != cc::AST_NODE_DECLARATION ||
            c->syms[s].kind != cc::AST_SYMBOL_VARIABLE ||
            c->syms[s].sc == cc::AST_STORAGE_TYPEDEF ||
            c->syms[s].sc == cc::AST_STORAGE_STATIC ||
            c->syms[s].sc == cc::AST_STORAGE_EXTERN ||
            (T(c, c->syms[s].ty)->flags & cc::AST_TYPE_FLAG_VLA) ||
            W->symbol_generations[s] != W->generation ||
            W->symbol_freed_generations[s] == W->generation)
            continue;
        uint64_t size = codegen_type_size(c, c->syms[s].ty);

        if (!size)
            size = 1;
        W->symbol_freed_generations[s] = W->generation;
        codegen::walk_slot_free_give(W, W->symbol_offsets[s], size);
    }
}

} // namespace codegen

template <class Target>
void walk_statement_emit_t(codegen_context *e, uint32_t n)
{
    walk_state *W = e->walk_state;
    uint32_t mark = W->temporary_slot_in_use_count;

    W->statement_depth++;
    uint32_t scope = codegen_debug_statement_enter(e, n, W->function_symbol);

    walk_statement_emit_inner_t<Target>(e, n);
    codegen_debug_statement_leave(e, scope);
    W->statement_depth--;
    /* the statement's temporaries are free for the next ones */
    while (W->temporary_slot_in_use_count > mark) {
        walk_temporary_slot t =
            W->temporary_slots_in_use[--W->temporary_slot_in_use_count];

        codegen::walk_slot_free_give(W, t.offset, t.size);
    }
}

template <class Target>
static void walk_statement_emit_inner_t(codegen_context *e, uint32_t n)
{
    cc::Context *c = e->compile_context;
    walk_state *W = e->walk_state;
    const cc::node *x;

    if (!n)
        return;
    x = N(n);
    if (!e->is_reachable &&
        !(e->unit->node_flags[n] & CODEGEN_NODE_HAS_LABEL) &&
        x->op != cc::AST_NODE_BLOCK)
        return; /* unreachable and no label or case in it: nothing to generate */
    e->current_location = x->loc;
    if (unlikely(e->unit->options->debug) && x->op != cc::AST_NODE_BLOCK)
        Target::op_dbgrow(e, x->loc);
    switch (x->op) {
    case cc::AST_NODE_BLOCK: {
        uint32_t vs =
            0; /* the block's first VLA: its saved sp is restored at the end */
        int cmark = W->cleanup_count, vmark = W->vla_count;

        for (uint32_t i = 0; i < x->c; i++) {
            const cc::node *d = N(c->lists[x->b + i]);

            if (!vs && d->op == cc::AST_NODE_DECLARATION &&
                c->syms[d->a].kind == cc::AST_SYMBOL_VARIABLE &&
                c->syms[d->a].sc != cc::AST_STORAGE_TYPEDEF &&
                c->syms[d->a].sc != cc::AST_STORAGE_STATIC &&
                c->syms[d->a].sc != cc::AST_STORAGE_EXTERN &&
                (T(c, c->syms[d->a].ty)->flags & cc::AST_TYPE_FLAG_VLA))
                vs = d->a;
            uint32_t from, to;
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
            if (d->op == cc::AST_NODE_DECLARATION &&
                c->syms[d->a].kind == cc::AST_SYMBOL_VARIABLE &&
                c->syms[d->a].sc != cc::AST_STORAGE_TYPEDEF &&
                c->syms[d->a].sc != cc::AST_STORAGE_STATIC &&
                c->syms[d->a].sc != cc::AST_STORAGE_EXTERN &&
                (T(c, c->syms[d->a].ty)->flags & cc::AST_TYPE_FLAG_VLA)) {
                if (W->vla_count == WALK_CLEANUP_MAX)
                    codegen_fatal_report(e, d->loc,
                                         "too many cleanup variables in scope");
                W->vla[W->vla_count++] = d->a;
            }
        }
        W->vla_count = vmark;
        if (W->cleanup_count > cmark) {
            walk_cleanups_run_t<Target>(e, cmark);
            W->cleanup_count = cmark;
        }
        if (vs) {
            codegen_lvalue l = {.kind = CODEGEN_LVALUE_FRAME,
                                .align = 8,
                                .offset = walk_local_slot_t<Target>(e, vs) + 8};
            int r = Target::op_treg(e);

            Target::op_load(e, r, &l, 8, false);
            Target::op_spset(e, r);
            /* left the normal way: a later entry (the next turn of a loop) has nothing of
               this instance to free, and freeing to its sp would free an alloca made since */
            for (uint32_t k = 0; k < x->c; k++) {
                const cc::node *d = N(c->lists[x->b + k]);

                if (d->op != cc::AST_NODE_DECLARATION ||
                    c->syms[d->a].kind != cc::AST_SYMBOL_VARIABLE ||
                    c->syms[d->a].sc == cc::AST_STORAGE_TYPEDEF ||
                    c->syms[d->a].sc == cc::AST_STORAGE_STATIC ||
                    c->syms[d->a].sc == cc::AST_STORAGE_EXTERN ||
                    !(T(c, c->syms[d->a].ty)->flags & cc::AST_TYPE_FLAG_VLA))
                    continue;
                codegen_lvalue z = {.kind = CODEGEN_LVALUE_FRAME,
                                    .align = 8,
                                    .offset =
                                        walk_local_slot_t<Target>(e, d->a) + 8};
                codegen_value zero = codegen_value_constant(0);
                int rz = Target::op_toreg(e, &zero);

                Target::op_store(e, rz, &z, 8);
                Target::op_tfree(e, rz);
            }
        }
        codegen::walk_block_locals_free_t<Target>(e, x);
        return;
    }
    case cc::AST_NODE_EXPRESSION:
        if (x->a && e->unit->options->opt &&
            !codegen_expression_has_side_effects(c, x->a)) {
            /* a plain load whose value is dropped: not even made, as clang -O2 ((void)RCU) */
            uint32_t t = x->a;

            while (N(t)->op == cc::AST_NODE_CAST && N(t)->a)
                t = N(t)->a;
            if (N(t)->op == cc::AST_NODE_VARIABLE ||
                N(t)->op == cc::AST_NODE_NUMBER)
                return;
        }
        if (x->a) {
            codegen_value v = walk_value_emit_t<Target>(e, x->a);

            walk_value_free_t<Target>(e, &v);
        }
        return;
    case cc::AST_NODE_DECLARATION:
        walk_declaration_emit_t<Target>(e, x);
        return;
    case cc::AST_NODE_IF: {
        cc::Value cv;
        int known = walk_condition_fold_t<Target>(e, x->a);
        if (known >= 0) {
            walk_constant_if_emit_t<Target>(e, x, known);
            return;
        }
        codegen_value test = codegen_value_none();
        uint32_t tc = x->a;

        while ((N(tc)->op == cc::AST_NODE_CAST && N(tc)->a) ||
               (N(tc)->op == cc::AST_NODE_UNARY &&
                N(tc)->aux == lex::LEX_TOKEN_EXCLAMATION))
            tc = N(tc)->a;
        /* (a call too: an inlined function or a folded builtin may give a constant,
		   if (!__builtin_strcmp(op, "<")), if (dax_mapping(m))) */
        if ((cc::eval(c, x->a, &cv) && cv.kind == cc::CC_VALUE_INTEGER) ||
            walk_expression_is_constant_t<Target>(e, x->a) ||
            N(tc)->op == cc::AST_NODE_CALL ||
            (N(tc)->op == cc::AST_NODE_STATEMENT_EXPRESSION &&
             !(e->unit->node_flags[tc] &
               CODEGEN_NODE_HAS_LABEL))) { /* (WARN_ON_ONCE(1): a constant from a statement expression) */
            /* Front-end constant_p can change after binding inline arguments.
			   Trust the generated value and retain condition effects exactly once. */
            test = walk_value_emit_t<Target>(e, x->a);
            if (test.kind == CODEGEN_VALUE_CONSTANT) {
                walk_constant_if_emit_t<Target>(e, x, test.integer != 0);
                return;
            }
        }
        uint32_t lelse = walk_label_new_t<Target>(e),
                 lend = walk_label_new_t<Target>(e);

        if (test.kind == CODEGEN_VALUE_NONE) {
            e->walk_state->condition_jumped = false;
            walk_condition_emit_t<Target>(e, x->a, false, lelse);
            if (e->walk_state->condition_jumped && e->is_reachable &&
                !(e->unit->node_flags[x->b] & CODEGEN_NODE_HAS_LABEL)) {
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
                               e, test, N(x->a)->ty,
                               codegen_type_primitive(cc::AST_TYPE_BOOL)),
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
    case cc::AST_NODE_WHILE: {
        uint32_t lhead = walk_label_new_t<Target>(e),
                 lbrk = walk_label_new_t<Target>(e);

        walk_label_place_t<Target>(e, lhead);
        walk_condition_emit_t<Target>(e, x->a, false, lbrk);
        walk_loop_push_t<Target>(e, lbrk, lhead);
        walk_statement_emit_t<Target>(e, x->b);
        W->loop_count--;
        Target::op_jump(e, lhead);
        walk_label_place_t<Target>(e, lbrk);
        return;
    }
    case cc::AST_NODE_DO: {
        uint32_t lhead = walk_label_new_t<Target>(e),
                 lcont = walk_label_new_t<Target>(e),
                 lbrk = walk_label_new_t<Target>(e);

        walk_label_place_t<Target>(e, lhead);
        walk_loop_push_t<Target>(e, lbrk, lcont);
        walk_statement_emit_t<Target>(e, x->b);
        W->loop_count--;
        walk_label_place_t<Target>(e, lcont);
        walk_condition_emit_t<Target>(e, x->a, true, lhead);
        walk_label_place_t<Target>(e, lbrk);
        return;
    }
    case cc::AST_NODE_FOR: {
        uint32_t lhead = walk_label_new_t<Target>(e),
                 lcont = walk_label_new_t<Target>(e),
                 lbrk = walk_label_new_t<Target>(e);
        uint32_t step = c->lists[x->c], body = c->lists[x->c + 1];
        int cmark =
            W->cleanup_count; /* a cleanup variable declared in the first clause: the loop's scope */

        if (x->a &&
            N(x->a)->op ==
                cc::AST_NODE_BLOCK) /* declarations: in scope until the loop ends */
            for (uint32_t i = 0; i < N(x->a)->c; i++)
                walk_statement_emit_t<Target>(e, c->lists[N(x->a)->b + i]);
        else
            walk_statement_emit_t<Target>(e, x->a);
        walk_label_place_t<Target>(e, lhead);
        if (x->b)
            walk_condition_emit_t<Target>(e, x->b, false, lbrk);
        walk_loop_push_t<Target>(e, lbrk, lcont);
        walk_statement_emit_t<Target>(e, body);
        W->loop_count--;
        walk_label_place_t<Target>(e, lcont);
        if (step) {
            codegen_value v = walk_value_emit_t<Target>(e, step);

            walk_value_free_t<Target>(e, &v);
        }
        Target::op_jump(e, lhead);
        walk_label_place_t<Target>(e, lbrk);
        if (W->cleanup_count > cmark) {
            walk_cleanups_run_t<Target>(e, cmark);
            W->cleanup_count = cmark;
        }
        return;
    }
    case cc::AST_NODE_SWITCH:
        walk_switch_emit_t<Target>(e, n);
        return;
    case cc::AST_NODE_CASE:
    case cc::AST_NODE_DEFAULT:
        if (!W->switch_is_constant || n == W->switch_selected_case)
            walk_label_place_t<Target>(
                e, walk_case_label_get_t<Target>(
                       e, n)); /* (a constant switch: the selected case only) */
        walk_statement_emit_t<Target>(e, x->c);
        return;
    case cc::AST_NODE_LABEL:
        walk_label_place_t<Target>(e, walk_user_label_find_t<Target>(e, x->a));
        if (c->labels[x->a].addr_taken)
            Target::op_named(
                e,
                CODEGEN_REFERENCE_MAKE(
                    CODEGEN_REFERENCE_LABEL,
                    x->a)); /* &&label: .Ltmp.lbl.N, as data initializers name it */
        walk_statement_emit_t<Target>(e, x->c);
        return;
    case cc::AST_NODE_GOTO:
        walk_goto_emit_t<Target>(e, x->a);
        e->is_reachable =
            false; /* (what follows is dead until a label: not emitted) */
        return;
    case cc::AST_NODE_BREAK:
    case cc::AST_NODE_CONTINUE: {
        int i = W->loop_count - 1;

        while (i >= 0 && x->op == cc::AST_NODE_CONTINUE &&
               !W->loop[i].continue_label)
            i--;
        if (i < 0)
            codegen_fatal_report(e, x->loc, "break/continue outside a loop");
        walk_cleanups_run_t<Target>(e, W->loop[i].cleanup_depth);
        uint32_t selected_2;
        if (x->op == cc::AST_NODE_BREAK) {
            selected_2 = W->loop[i].break_label;
        } else {
            selected_2 = W->loop[i].continue_label;
        }
        Target::op_jump(e, selected_2);
        e->is_reachable = false;
        return;
    }
    case cc::AST_NODE_RETURN:
        if (Target::op_tail_return(e, x->a)) {
            e->is_reachable = false;
            return;
        }
        if (W->inline_call) {
            /* an inlined call's return: the value to its slot, then past the body */
            walk_inline_call *I = W->inline_call;
            bool cleaned = false;

            if (x->a && KIND(c, I->return_type) != cc::AST_TYPE_VOID) {
                const cc::node *result = N(x->a);
                codegen_lvalue t = {.kind = CODEGEN_LVALUE_FRAME,
                                    .align = 16,
                                    .offset = I->return_slot};

                /* The inline result slot is private until the call finishes. */
                if (result->op == cc::AST_NODE_COMPOUND_LITERAL &&
                    result->ty == I->return_type &&
                    codegen_type_is_record(c, result->ty) &&
                    !AST_QUALIFIED_TYPE_QUALIFIERS(result->ty) &&
                    !(T(c, result->ty)->flags & cc::AST_TYPE_FLAG_ATOMIC) &&
                    codegen_symbol_is_local_variable(c, result->b)) {
                    t.align = codegen_type_alignment(c, result->ty);
                    walk_initializer_emit_t<Target>(e, &t, result->ty,
                                                    result->a);
                    I->constant_is_ok = false;
                } else {
                    codegen_value v = walk_value_emit_t<Target>(e, x->a);

                    /* a local returned in memory with cleanups to run: they
                       run first, and their changes are seen, as for the
                       call itself (clang returns the local in place) */
                    if (walk_type_is_in_memory_t<Target>(e, I->return_type) &&
                        W->cleanup_count > I->cleanup_base &&
                        result->op == cc::AST_NODE_VARIABLE &&
                        codegen_symbol_is_local_variable(c, result->a)) {
                        int r = walk_value_to_register_t<Target>(e, &v);
                        codegen_lvalue keep = {
                            .kind = CODEGEN_LVALUE_FRAME,
                            .align = 8,
                            .offset = walk_slot_temporary_t<Target>(e, 8, 8)};

                        Target::op_store(e, r, &keep, 8);
                        Target::op_tfree(e, r);
                        walk_cleanups_run_t<Target>(e, I->cleanup_base);
                        cleaned = true;
                        r = Target::op_treg(e);
                        Target::op_load(e, r, &keep, 8, false);
                        v = walk_value_from_register_t<Target>(r);
                    }
                    if (v.kind == CODEGEN_VALUE_CONSTANT &&
                        (!I->any_return ||
                         (I->constant_is_ok &&
                          I->constant.integer == v.integer)) &&
                        !walk_type_is_in_memory_t<Target>(e, I->return_type) &&
                        !codegen_type_is_float(c, I->return_type)) {
                        I->constant = v;
                    } else {
                        I->constant_is_ok = false;
                    }
                    if (walk_type_is_in_memory_t<Target>(e, I->return_type)) {
                        v = walk_lvalue_store_memory_t<Target>(
                            e, &t, I->return_type, v);
                        walk_value_free_t<Target>(e, &v);
                    } else {
                        int r = walk_value_to_register_t<Target>(e, &v);

                        Target::op_store(
                            e, r, &t,
                            walk_type_size_t<Target>(c, I->return_type));
                        Target::op_tfree(e, r);
                    }
                }
                I->any_return = true;
            } else if (x->a) {
                codegen_value v = walk_value_emit_t<Target>(e, x->a);

                walk_value_free_t<Target>(e, &v);
            }
            if (!cleaned)
                walk_cleanups_run_t<Target>(e, I->cleanup_base);
            Target::op_jump(e, I->end_label);
            e->is_reachable = false;
            return;
        }
        if (x->a && walk_type_is_in_memory_t<Target>(e, W->return_type)) {
            /* the object's address; a size not a multiple of 8 through a slot of whole words */
            codegen_value v = walk_value_emit_t<Target>(e, x->a);
            int r = walk_value_to_register_t<Target>(e, &v);

            if (W->cleanup_count) {
                /* the cleanups run after the value is taken: a copy, except of a local
				   itself (clang returns it in place: the cleanups' changes are seen) */
                if (!(N(x->a)->op == cc::AST_NODE_VARIABLE &&
                      codegen_symbol_is_local_variable(c, N(x->a)->a))) {
                    codegen_lvalue t = {
                        .kind = CODEGEN_LVALUE_FRAME,
                        .align = 16,
                        .offset = walk_slot_temporary_t<Target>(
                            e, codegen_type_size(c, W->return_type), 16)};
                    int rt = Target::op_laddr(e, &t);

                    Target::op_copy(e, rt, r,
                                    codegen_type_size(c, W->return_type));
                    Target::op_tfree(e, r);
                    r = rt;
                }
                walk_cleanups_run_t<Target>(e, 0);
            }

            if (!W->return_record.is_in_memory && W->return_record.size % 8) {
                codegen_lvalue t = {
                    .kind = CODEGEN_LVALUE_FRAME,
                    .align = 8,
                    .offset = walk_slot_temporary_t<Target>(
                        e,
                        (W->return_record.size + 7) & ~static_cast<uint64_t>(7),
                        8)};
                int rt = Target::op_laddr(e, &t);

                Target::op_copy(e, rt, r, W->return_record.size);
                Target::op_tfree(e, r);
                r = rt;
            }
            Target::op_retrec(e, r, &W->return_record, W->return_label);
        } else if (x->a && KIND(c, W->return_type) != cc::AST_TYPE_VOID) {
            codegen_value v = walk_value_emit_t<Target>(e, x->a);

            if (W->cleanup_count) {
                /* the value parked while the cleanups run */
                codegen_lvalue t = {.kind = CODEGEN_LVALUE_FRAME,
                                    .align = 8,
                                    .offset =
                                        walk_slot_temporary_t<Target>(e, 8, 8)};
                int r = walk_value_to_register_t<Target>(e, &v);

                Target::op_store(e, r, &t, 8);
                Target::op_tfree(e, r);
                walk_cleanups_run_t<Target>(e, 0);
                v = VCC_LITERAL(
                    codegen_value, .kind = CODEGEN_VALUE_REGISTER,
                    .register_number =
                        (uint8_t)(codegen_type_is_float(c, W->return_type)
                                      ? Target::op_ftreg(e)
                                      : Target::op_treg(e)));
                Target::op_load(e, v.register_number, &t, 8, false);
            }
            Target::op_ret(e, &v, W->return_type, W->return_label);
        } else {
            if (x->a) {
                codegen_value v = walk_value_emit_t<Target>(e, x->a);

                walk_value_free_t<Target>(e, &v);
            }
            walk_cleanups_run_t<Target>(e, 0);
            Target::op_ret(e, nullptr,
                           codegen_type_primitive(cc::AST_TYPE_VOID),
                           W->return_label);
        }
        e->is_reachable = false;
        return;
    case cc::AST_NODE_ASM: {
        e->known_values_valid = 0;
        const ast_asm_statement *a = &c->asms[x->a];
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
    case cc::AST_NODE_GOTO_INDIRECT: {
        codegen_value v = walk_value_emit_t<Target>(e, x->a);

        Target::op_jumpr(e, walk_value_to_register_t<Target>(e, &v));
        return;
    }
    default:
        codegen_fatal_report(e, x->loc,
                             "x86-64: unsupported statement (node %d)", x->op);
    }
}

/* ---------------- inlining ---------------- */

#define WALK_INLINE_NODE_MAX 40 /* AST nodes: a few statements (as arm64) */

template <class Target>
bool walk_symbol_constant_get_t(codegen_context *e, uint32_t s,
                                codegen_value *v)
{
    walk_state *W = e->walk_state;

    if (W->constant_generations[s] != W->generation)
        return false;
    *v = W->constant_values[s];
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
static bool walk_passes_wide_vector_t(cc::Context *c, cc::ast_qualified_type t)
{
    const cc::ctype *ft = T(c, t);

    if (codegen_type_is_vector(c, ft->base) &&
        codegen_type_size(c, ft->base) == 32)
        return true;
    for (uint32_t i = 0; i < ft->n; i++) {
        cc::ast_qualified_type p = c->params[ft->aux + i];
        if (codegen_type_is_vector(c, p) && codegen_type_size(c, p) == 32)
            return true;
    }
    return false;
}

/* a tiny static function clang would inline: no opaque inline asm, no locals aligned above 16
   (either could need registers the caller's frame holds) */
template <class Target>
bool walk_call_can_inline_t(codegen_context *e, uint32_t s, uint32_t call)
{
    cc::Context *c = e->compile_context;
    const cc::sym *y = &c->syms[s];
    const cc::ctype *ft = T(c, y->ty);

    if (!(y->flags & cc::AST_SYMBOL_FLAG_DEFINED) || !y->body ||
        (ft->flags &
         (cc::AST_TYPE_FLAG_VARIADIC | cc::AST_TYPE_FLAG_NO_PROTOTYPE)) ||
        N(y->body)->aux > 64)
        return false;
    if (CODEGEN_IS_X64(c)) {
        uint32_t caller;
        if (e->walk_state->inline_call) {
            caller = e->walk_state->inline_call->function;
        } else {
            caller = e->walk_state->function_symbol;
        }
        x86_features need = cc::x86_features_get(c, s),
                     have = cc::x86_features_get(c, caller);
        if (!x86_features_subset(need, have)) {
            if (y->flags & cc::AST_SYMBOL_FLAG_ALWAYS_INLINE)
                for (unsigned bit = 0; bit < X86_FEATURE_COUNT; bit++)
                    if (x86_feature_has(need, bit) &&
                        !x86_feature_has(have, bit))
                        codegen_fatal_report(
                            e, e->current_location,
                            "always_inline function requires target feature "
                            "'%s', but the caller is compiled without it",
                            x86_feature_names[bit]);
            return false;
        }
    }
    for (uint32_t i = 0; i < N(y->body)->aux; i++)
        if (codegen_type_is_variably_modified(
                c, c->syms[c->lists[N(y->body)->a + i]].ty))
            return false; /* (a parameter's VLA sizes) */
    /* a copy takes its arguments as the parameters' own values: not where a
	 * redeclaration made the call pass another kind of object (a transparent
	 * union for a pointer) */
    for (uint32_t i = 0; call && i < N(call)->c && i < N(y->body)->aux; i++)
        if (codegen_type_is_record(c, N(c->lists[N(call)->b + i])->ty) !=
            codegen_type_is_record(c, c->syms[c->lists[N(y->body)->a + i]].ty))
            return false;
    /* VIR passes no 32-byte vector: a static function that does is inlined
       whatever its shape, as its call would take the caller out of VIR */
    bool wide = false;
    if constexpr (Target::is_vir) {
        wide = e->vir_try && CODEGEN_IS_X64(c) &&
               y->sc == cc::AST_STORAGE_STATIC &&
               walk_passes_wide_vector_t<Target>(c, y->ty);
    }
    (void)wide; /* (the direct emitter's instance) */
    if (!(y->flags & cc::AST_SYMBOL_FLAG_ALWAYS_INLINE)) {
        uint32_t lim = WALK_INLINE_NODE_MAX;

        if (!e->unit->options->opt)
            return false;
        if (y->flags & cc::AST_SYMBOL_FLAG_NOINLINE)
            return false;
        if (codegen::inline_frame_too_large(e->unit, c, s))
            return false;
        /* VIR inlines an external function of this unit too, as clang, unless
		 * it is weak; the direct emitter only static and inline ones */
        bool external = !(y->flags & (cc::AST_SYMBOL_FLAG_INLINE |
                                      cc::AST_SYMBOL_FLAG_LINKONCE)) &&
                        y->sc != cc::AST_STORAGE_STATIC;
        bool vir_walk = false;
        if constexpr (Target::is_vir) {
            vir_walk = e->vir_try;
        }
        if (external && (!vir_walk || (y->flags & cc::AST_SYMBOL_FLAG_WEAK)))
            return false;
        /* each copy keeps a by-value record in the caller's frame, one per
		 * call: a large one stays a call (gcc bounds the frame's growth) */
        for (uint32_t i = 0; external && i < N(y->body)->aux; i++) {
            cc::ast_qualified_type pt = c->syms[c->lists[N(y->body)->a + i]].ty;

            if (codegen_type_is_record(c, pt) && codegen_type_size(c, pt) > 256)
                return false;
        }
        if constexpr (Target::is_vir) {
            /* VIR: per call site by the callee's size with the callees it inlines itself
		   (codegen_inline_size, bottom-up as LLVM), so nested copies cannot grow exponentially; a
		   static function called once is its only copy, so inlined up to a large body
		   (clang's last-call-to-static bonus) */
            if (e->vir_try && e->unit->inline_sizes) {
                uint32_t caller;
                if (e->walk_state->inline_call) {
                    caller = e->walk_state->inline_call->function;
                } else {
                    caller = e->walk_state->function_symbol;
                }
                /* Keep the ordinary/context budget when the caller already
			 * exceeds the large-copy budget: even one copy can grow its
			 * allocation unit and register pressure substantially. */
                bool once;
                uint32_t size;

                codegen_function_walk_ensure(e->unit, c, caller);
                once = (e->unit->once[s] & 1) &&
                       y->sc == cc::AST_STORAGE_STATIC &&
                       !codegen_symbol_attributes(c, s)->used &&
                       e->unit->function_node_counts[caller] <=
                           WALK_INLINE_ONCE_MAX;
                /* a call in no loop is run seldom, so only a small callee earns
			 * its copy there, as gcc and clang weigh a call by how often it
			 * runs; `inline` functions (in C++ templates and in-class ones
			 * too) and constant arguments keep the larger limits */
                /* (a switch is on the loop stack too; the entries of the callers
			 * stay on it inside an inlined copy) */
                bool in_loop = false;

                for (const auto &loop : common::vspan(
                         e->walk_state->loop, e->walk_state->loop_count))
                    in_loop |= loop.continue_label != 0;
                lim = WALK_INLINE_VIR_MAX;
                if (once)
                    lim = WALK_INLINE_ONCE_MAX;
                else if (!(y->flags & (cc::AST_SYMBOL_FLAG_INLINE |
                                       cc::AST_SYMBOL_FLAG_LINKONCE)) &&
                         !in_loop)
                    lim = WALK_INLINE_VIR_OUTSIDE_LOOP_MAX;
                /* codegen_inline_size includes the same constant-argument sites bottom-up,
			 * so selected nested copies are included in the caller's bound. */
                if (once) {
                    size = 0;
                } else {
                    size = codegen_inline_size(e->unit, c, s);
                }
                if (!once && size > lim &&
                    size <= WALK_INLINE_CONSTANT_FACTOR * WALK_INLINE_VIR_MAX &&
                    codegen_inline_has_constant_argument(e->unit, c, s, call))
                    lim = WALK_INLINE_CONSTANT_FACTOR * WALK_INLINE_VIR_MAX;
                codegen_function_prepass_request(e, s);
                if (!once && !wide && size > lim)
                    return false;
                if (wide)
                    lim = WALK_INLINE_ONCE_MAX;
            }
        }
        codegen_function_prepass_request(e, s);
        if (e->unit->function_node_counts[s] > lim)
            return false; /* (a tiny static function too, as clang: an empty stub drops its arguments) */
        /* (VIR's instance accepts crc32q's asm: walk.h is included once
           in the unity build, so this is tested here, not through a macro of walk.h) */
        if constexpr (Target::is_vir) {
            if (!wide &&
                !(y->flags & (cc::AST_SYMBOL_FLAG_INLINE |
                              cc::AST_SYMBOL_FLAG_LINKONCE)) &&
                !codegen_statement_is_tiny(c, y->body, true))
                return false;
        } else {
            if (!(y->flags & (cc::AST_SYMBOL_FLAG_INLINE |
                              cc::AST_SYMBOL_FLAG_LINKONCE)) &&
                !codegen_statement_is_tiny(c, y->body, false))
                return false;
        }
    }
    codegen_function_walk_ensure(e->unit, c, s);
    if (e->unit->symbol_flags[s] & CODEGEN_SYMBOL_NO_INLINE)
        return false;
    if constexpr (Target::is_vir) {
        /* VIR names each address-taken label once per function: no copies */
        if (e->vir_try &&
            (e->unit->node_flags[y->body] & CODEGEN_NODE_LABEL_ADDRESS))
            return false;
    }
    if constexpr (Target::is_vir) {
        if (e->vir_try && e->unit->once && (e->unit->once[s] & 2))
            return false; /* (calls setjmp: prepass.c) */
    }
    if (s == e->walk_state->function_symbol || e->walk_state->depth >= 16)
        return false;
    if constexpr (Target::is_vir) {
        if (e->vir_try && e->unit->inline_sizes &&
            codegen_recursion_group(e->unit, c, s) ==
                codegen_recursion_group(
                    e->unit, c,
                    e->walk_state->inline_call
                        ? e->walk_state->inline_call->function
                        : e->walk_state->function_symbol))
            return false; /* (its own recursion group: codegen_recursion_group) */
    }
    for (walk_inline_call *I = e->walk_state->inline_call; I; I = I->outer)
        if (I->function == s)
            return false;
    return true;
}

template <class Target>
codegen_value walk_call_inline_t(codegen_context *e, uint32_t n, uint32_t s)
{
    cc::Context *c = e->compile_context;
    walk_state *W = e->walk_state;
    const cc::node *x = N(n), *body = N(c->syms[s].body);
    walk_inline_call I = {.outer = W->inline_call,
                          .function = s,
                          .end_label = walk_label_new_t<Target>(e),
                          .call = n,
                          .return_type = T(c, c->syms[s].ty)->base,
                          .cleanup_base = W->cleanup_count,
                          .vla_base = W->vla_count,
                          .constant_is_ok = true};
    uint32_t inst0 = W->instance;
    int64_t saved_sp = 0;
    codegen_value res;

    uint32_t lmark = 0;

    memcpy(I.caller_array_elements, W->array_elements,
           sizeof I.caller_array_elements),
        I.caller_array_element_count = W->array_element_count;
    codegen_function_prepass_request(e, s);
    if (KIND(c, I.return_type) != cc::AST_TYPE_VOID)
        I.return_slot = walk_slot_temporary_t<Target>(
            e,
            codegen_type_size(c, I.return_type)
                ? codegen_type_size(c, I.return_type)
                : 8,
            codegen_type_alignment(c, I.return_type) < 8
                ? 8
                : codegen_type_alignment(c, I.return_type));
    /* the arguments in order, each parked (a constant kept), then bound to the parameters: an
	   argument that inlines the same function again cannot overwrite them */
    {
        codegen_value av[64];
        int64_t as[64];

        for (uint32_t i = 0; i < body->aux; i++) {
            uint32_t p = c->lists[body->a + i];
            cc::ast_qualified_type pt = c->syms[p].ty;
            /* an argument the copy never reads, without side effects: not evaluated, as clang
			   (the kernel's __acquire_shared_ctx_lock(RCU): RCU is an extern never defined) */
            codegen_value v =
                i < x->c && ((e->unit->symbol_flags[p] & CODEGEN_SYMBOL_USED) ||
                             codegen_expression_has_side_effects(
                                 c, c->lists[x->b + i]) ||
                             walk_type_is_in_memory_t<Target>(e, pt) ||
                             codegen_type_is_float(c, pt))
                    ? walk_value_emit_t<Target>(e, c->lists[x->b + i])
                    : codegen_value_constant(0);

            as[i] = 0;
            /* (an address constant, &key, stays one too: an asm "i" operand in the copy) */
            bool kaddr = v.kind == CODEGEN_VALUE_ADDRESS &&
                         codegen_type_is_pointer(c, pt) &&
                         !walk_symbol_address_may_be_zero_t<Target>(c, v);

            if ((v.kind != CODEGEN_VALUE_CONSTANT && !kaddr) ||
                walk_type_is_in_memory_t<Target>(e, pt) ||
                codegen_type_is_float(c, pt)) {
                codegen_lvalue l = {
                    .kind = CODEGEN_LVALUE_FRAME,
                    .align = 8,
                    .offset = walk_slot_temporary_t<Target>(
                        e,
                        codegen_type_size(c, pt) ? codegen_type_size(c, pt) : 8,
                        codegen_type_alignment(c, pt) < 8
                            ? 8
                            : codegen_type_alignment(c, pt))};

                as[i] = static_cast<int64_t>(l.offset);
                if (walk_type_is_in_memory_t<Target>(e, pt)) {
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
        lmark = W->local_slot_count;
        W->inline_local_depth++;
        for (uint32_t i = 0; i < body->aux; i++) {
            uint32_t p = c->lists[body->a + i];
            cc::ast_qualified_type pt = c->syms[p].ty;
            codegen_lvalue l,
                t = {.kind = CODEGEN_LVALUE_FRAME, .align = 8, .offset = as[i]};
            codegen_value v;

            if (!as[i] &&
                !(e->unit->symbol_flags[p] &
                  (CODEGEN_SYMBOL_WRITTEN | CODEGEN_SYMBOL_CONSTANT_WRITTEN)) &&
                !(AST_QUALIFIED_TYPE_QUALIFIERS(pt) &
                  cc::AST_QUALIFIER_VOLATILE) &&
                !codegen_symbol_attributes(c, p)->cleanup) {
                W->constant_generations[p] = W->generation;
                W->constant_values[p] =
                    av[i].kind == CODEGEN_VALUE_ADDRESS
                        ? av[i]
                        : codegen_value_constant(
                              codegen_integer_truncate(c, av[i].integer, pt));
                continue;
            }
            /* the home the copy's body reads: a lowering's variable of the copy's own instance
			   (VIR), else the frame slot */
            W->instance = W->instance_count + 1;
            if (!Target::op_local(e, p, &l))
                l = VCC_LITERAL(codegen_lvalue, .kind = CODEGEN_LVALUE_FRAME,
                                .align = codegen_symbol_alignment(c, p),
                                .offset = walk_local_slot_t<Target>(e, p));
            W->instance = inst0;
            W->constant_generations[p] = 0;
            if ((av[i].kind == CODEGEN_VALUE_CONSTANT ||
                 (av[i].kind == CODEGEN_VALUE_ADDRESS &&
                  codegen_type_is_pointer(c, pt) &&
                  !walk_symbol_address_may_be_zero_t<Target>(c, av[i]))) &&
                !walk_type_is_in_memory_t<Target>(e, pt) &&
                !codegen_type_is_float(c, pt) &&
                W->parameter_constant_count < 16) {
                int k;

                for (int j = 0; j < W->parameter_constant_count;
                     j++) /* (an earlier copy's binding) */
                    if (W->parameter_constants[j].symbol == p)
                        W->parameter_constants[j] =
                            W->parameter_constants
                                [--W->parameter_constant_count],
                        j--;
                k = W->parameter_constant_count++;
                W->parameter_constants[k].symbol = p,
                W->parameter_constants[k].generation = W->generation,
                W->parameter_constants[k].instance = 0,
                W->parameter_constants[k].value = av[i];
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

        if (W->cleanup_count) {
            uint32_t cs = W->cleanups[W->cleanup_count - 1];

            if (W->cleanup_symbol_generations[cs] == W->generation) {
                top = W->cleanup_symbol_nodes[cs];
            } else {
                top = 0;
            }
        }
        walk_vla_scan_t<Target>(e, c->syms[s].body, &top);
    }
    /* alloca belongs to this function instance, including its early returns. */
    if (e->unit->node_flags[c->syms[s].body] & CODEGEN_NODE_HAS_ALLOCA) {
        codegen_lvalue l = {.kind = CODEGEN_LVALUE_FRAME,
                            .align = 8,
                            .offset = saved_sp =
                                walk_slot_temporary_t<Target>(e, 8, 8)};
        int r = Target::op_spget(e);
        Target::op_store(e, r, &l, 8);
        Target::op_tfree(e, r);
    }
    W->instance = ++W->instance_count;
    W->inline_call = &I;
    W->depth++;
    /* (the body's branches decide nothing for a condition the call is in: a
	   while (1) in it would make the caller's if drop its then branch) */
    bool condition_jumped = W->condition_jumped;
    walk_statement_emit_t<Target>(e, c->syms[s].body);
    W->condition_jumped = condition_jumped;
    W->depth--;
    W->inline_local_depth--;
    /* the copy's locals and parameters are dead: their slots free, the symbols unbound */
    while (W->local_slot_count > lmark) {
        walk_local_slot_entry l = W->local_slots[--W->local_slot_count];

        W->symbol_generations[l.symbol] = 0;
        codegen::walk_slot_free_give(W, l.offset, l.size);
    }
    W->inline_call = I.outer;
    W->instance = inst0;
    walk_label_place_t<Target>(e, I.end_label);
    if (saved_sp) {
        codegen_lvalue l = {
            .kind = CODEGEN_LVALUE_FRAME, .align = 8, .offset = saved_sp};
        int r = Target::op_treg(e);
        Target::op_load(e, r, &l, 8, false);
        Target::op_spset(e, r);
    }
    /* the callee cannot touch the caller's non-escaping local arrays: their known
	   elements (the snapshot at the call) hold past the copy's labels */
    memcpy(W->array_elements, I.caller_array_elements,
           sizeof I.caller_array_elements),
        W->array_element_count = I.caller_array_element_count;
    if (KIND(c, I.return_type) == cc::AST_TYPE_VOID)
        return codegen_value_constant(0);
    if (I.any_return && I.constant_is_ok)
        return I.constant;
    {
        codegen_lvalue t = {
            .kind = CODEGEN_LVALUE_FRAME, .align = 16, .offset = I.return_slot};

        if (walk_type_is_in_memory_t<Target>(e, I.return_type))
            return VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_REGISTER,
                               .register_number =
                                   (uint8_t)Target::op_laddr(e, &t));
        res = VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_REGISTER,
                          .register_number =
                              (uint8_t)(codegen_type_is_float(c, I.return_type)
                                            ? Target::op_ftreg(e)
                                            : Target::op_treg(e)));
        Target::op_load(e, res.register_number, &t,
                        walk_type_size_t<Target>(c, I.return_type),
                        walk_type_is_signed_t<Target>(c, I.return_type));
        return res;
    }
}

/* ---------------- the function ---------------- */

template <class Target>
static bool walk_function_is_main_t(cc::Context *c, uint32_t s)
{
    const cc::sym *y = &c->syms[s];

    return y->depth == 0 && y->sc != cc::AST_STORAGE_STATIC &&
           CODEGEN_IDENTIFIER_IS(y->name, "main");
}

template <class Target>
static void walk_function_emit_t(codegen_context *e, uint32_t s)
{
    em_switch_values_reset(e);
    cc::Context *c = e->compile_context;
    const cc::sym *y = &c->syms[s];
    const cc::ctype *ft = T(c, y->ty);
    const cc::node *body = N(y->body);
    walk_state *W = walk_state_get_t<Target>(e);
    walk_argument pabuf[256];
    walk_argument *pa = static_cast<walk_argument *>(
        body->aux > sizeof pabuf / sizeof *pabuf
            ? malloc(static_cast<size_t>(body->aux) * sizeof *pa)
            : pabuf);

    codegen_function_prepass_request(e, s);
    W->generation++;
    W->frame_offset = 0;
    codegen_debug_function_begin(e);
    W->frame_alignment = 16;
    W->temporary_slot_in_use_count = W->temporary_slot_free_count =
        W->statement_depth = W->local_slot_count = W->inline_local_depth = 0;
    W->label_count = 0;
    W->loop_count = 0;
    W->case_count = 0;
    W->return_type = ft->base;
    W->function_symbol = s;
    e->known_value_count = e->array_element_count = e->known_values_valid = 0;
    W->return_record = VCC_LITERAL(walk_argument, 0);
    W->cleanup_count = W->vla_count = 0;
    W->instance = 0;
    W->inline_call = nullptr;
    W->depth = 0;
    e->top_symbol = s;
    e->is_reachable = true;
    e->has_calls = false;
    e->current_location = y->loc;
    Target::op_begin(e, s);
    if (_setjmp(e->bail_jump)) {
        if (pa != pabuf)
            free(pa);
        return; /* efatal: the function is not emitted, the error counted */
    }
    if (!pa)
        codegen_fatal_report(e, y->loc, "out of memory");
    if (e->unit->options->sprot) {
        W->canary =
            static_cast<int32_t>(walk_slot_temporary_t<Target>(e, 8, 8));
    } else {
        W->canary = 0;
    }
    W->stack_pointer_needed = e->unit->options->sprot == 3;
    if (KIND(c, W->return_type) != cc::AST_TYPE_VOID) {
        int k = KIND(c, W->return_type);

        if (((k == cc::AST_TYPE_INT128 || k == cc::AST_TYPE_UINT128) &&
             !Target::op_i128mem()))
            codegen_fatal_report(e, y->loc,
                                 "x86-64: this return type is not supported "
                                 "yet (PLAN-x86.md X3)");
    }
    W->return_label = walk_label_new_t<Target>(e);
    Target::op_locals_begin(e, s);
    em_abi(e, y->ty);
    if (walk_type_is_in_memory_t<Target>(e, W->return_type)) {
        Target::op_classify(e, W->return_type, &W->return_record, false);
        W->return_record.slot = walk_slot_temporary_t<Target>(
            e, 8, 8); /* (memory: the hidden pointer's slot) */
    }
    /* Parameters: slots unless the lowering selected a persistent register home. */
    for (uint32_t i = 0; i < body->aux; i++) {
        uint32_t p = c->lists[body->a + i];
        cc::ast_qualified_type pt = c->syms[p].ty;
        int k = KIND(c, pt);

        if (((k == cc::AST_TYPE_INT128 || k == cc::AST_TYPE_UINT128) &&
             !Target::op_i128mem()))
            codegen_fatal_report(e, c->syms[p].loc,
                                 "x86-64: this parameter type is not supported "
                                 "yet (PLAN-x86.md X3)");
        if ((ft->flags & cc::AST_TYPE_FLAG_NO_PROTOTYPE) &&
            k == cc::AST_TYPE_FLOAT)
            pt = codegen_type_primitive(
                cc::AST_TYPE_DOUBLE); /* K&R: received as the caller promoted it */
        Target::op_classify(e, pt, &pa[i], false);
        codegen_lvalue home;
        if (Target::op_local(e, p, &home)) {
            pa[i].slot = 0;
        } else if (Target::op_byref(e, p)) {
            pa[i].slot = walk_slot_permanent_kind_t<Target>(
                e, 8, 8, WALK_SLOT_PARAMETER);
        } else {
            pa[i].slot = walk_slot_permanent_kind_t<Target>(
                e,
                pa[i].size > 8 ? (pa[i].size + 7) & ~static_cast<uint64_t>(7)
                               : 8,
                pa[i].align, WALK_SLOT_PARAMETER);
        } /* (sdepth is 0: walk_slot_temporary was walk_slot_permanent) */
    }
    em_abi(e, y->ty);
    Target::op_params(e, pa, static_cast<int>(body->aux),
                      walk_type_is_in_memory_t<Target>(e, W->return_type)
                          ? &W->return_record
                          : nullptr,
                      (ft->flags & cc::AST_TYPE_FLAG_VARIADIC) != 0);
    for (uint32_t i = 0; i < body->aux; i++) {
        uint32_t p = c->lists[body->a + i];

        W->symbol_generations[p] = W->generation;
        W->symbol_offsets[p] = pa[i].slot;
        /* (-g: a byref parameter's slot holds the address of the caller's
		   copy) */
        if (pa[i].slot) {
            bool byref = Target::op_byref(e, p);
            codegen_debug_local_add(e, p, pa[i].slot, !Target::is_vir, byref);
        }
        /* (a parameter in a lowering's variable, VIR's: op_params narrowed it) */
        if ((ft->flags & cc::AST_TYPE_FLAG_NO_PROTOTYPE) && pa[i].slot &&
            KIND(c, c->syms[p].ty) == cc::AST_TYPE_FLOAT) {
            /* the double narrowed to the float the parameter is, in place */
            codegen_lvalue l = {
                .kind = CODEGEN_LVALUE_FRAME, .align = 8, .offset = pa[i].slot};
            codegen_value v = {.kind = CODEGEN_VALUE_REGISTER,
                               .register_number =
                                   static_cast<uint8_t>(Target::op_ftreg(e))};
            int r;

            Target::op_load(e, v.register_number, &l, 8, false);
            v = Target::op_cvt(e, v,
                               codegen_type_primitive(cc::AST_TYPE_DOUBLE),
                               codegen_type_primitive(cc::AST_TYPE_FLOAT));
            r = v.register_number;
            Target::op_store(e, r, &l, 4);
            Target::op_tfree(e, r);
        }
    }
    for (uint32_t i = 0; i < body->aux; i++) { /* int (*a)[n]: n as on entry */
        cc::ast_qualified_type pt = c->syms[c->lists[body->a + i]].ty;

        if (unlikely(codegen_type_is_variably_modified(c, pt)))
            walk_vla_sizes_evaluate_t<Target>(e, pt, true);
    }
    W->cleanup_node_count = 0;
    {
        uint32_t top = 0;

        walk_vla_scan_t<Target>(e, y->body, &top);
    }
    /* exceptions: a function with cleanup variables gets an exception table (every call's bounds, the
	   landing pads that run the cleanups live there): x86-64's direct emitter, and VIR's invokes and
	   landing pads (codegen/vir/exceptions.cpp) */
    W->eh_nsites = W->eh_marks = 0, W->eh_in_pads = 0;
    memset(&W->eh_lsda, 0, sizeof W->eh_lsda);
    W->eh_vir = 0;
    W->eh_cleanup_limit = INT32_MAX;
    W->eh_fn = e->unit->options->eh && e->unit->options->cfi &&
               W->cleanup_node_count > 0 && c->eh_resume_sym;
    em_tail_sites_find(e, s);
    walk_statement_emit_t<Target>(e, y->body);
    if (walk_function_is_main_t<Target>(c, s) &&
        KIND(c, W->return_type) == cc::AST_TYPE_INT) {
        codegen_value z = codegen_value_constant(0);

        Target::op_ret(
            e, &z, codegen_type_primitive(cc::AST_TYPE_INT),
            W->return_label); /* falling off the end of main returns 0 */
    }
    if (W->eh_fn)
        Target::op_eh_pads(e); /* (before the return label, jumped over) */
    walk_label_place_t<Target>(e, W->return_label);
    Target::op_finish(e, s);
    if (pa != pabuf)
        free(pa);
}

/* for the walker files compiled on their own */
template bool walk_branch_entry_check_t<x64_walk_target>(cc::Context *c,
                                                         uint32_t n);
template bool walk_call_can_inline_t<x64_walk_target>(codegen_context *e,
                                                      uint32_t s,
                                                      uint32_t call);
template codegen_value
walk_call_inline_t<x64_walk_target>(codegen_context *e, uint32_t n, uint32_t s);
template void walk_cleanups_run_t<x64_walk_target>(codegen_context *e, int to);
template void walk_initializer_emit_t<x64_walk_target>(codegen_context *e,
                                                       const codegen_lvalue *d,
                                                       cc::ast_qualified_type t,
                                                       uint32_t init);
template uint32_t walk_label_new_t<x64_walk_target>(codegen_context *e);
template void walk_label_place_t<x64_walk_target>(codegen_context *e,
                                                  uint32_t label);
template int64_t walk_slot_permanent_t<x64_walk_target>(codegen_context *e,
                                                        uint64_t size,
                                                        uint32_t align);
template int64_t walk_slot_permanent_kind_t<x64_walk_target>(codegen_context *e,
                                                             uint64_t size,
                                                             uint32_t align,
                                                             int kind);
template int64_t walk_slot_temporary_t<x64_walk_target>(codegen_context *e,
                                                        uint64_t size,
                                                        uint32_t align);
template walk_state *walk_state_get_t<x64_walk_target>(codegen_context *e);
template void walk_statement_emit_t<x64_walk_target>(codegen_context *e,
                                                     uint32_t n);
template bool walk_symbol_constant_get_t<x64_walk_target>(codegen_context *e,
                                                          uint32_t s,
                                                          codegen_value *v);
template bool walk_branch_entry_check_t<virbuild_walk_target>(cc::Context *c,
                                                              uint32_t n);
template bool walk_call_can_inline_t<virbuild_walk_target>(codegen_context *e,
                                                           uint32_t s,
                                                           uint32_t call);
template codegen_value
walk_call_inline_t<virbuild_walk_target>(codegen_context *e, uint32_t n,
                                         uint32_t s);
template void walk_cleanups_run_t<virbuild_walk_target>(codegen_context *e,
                                                        int to);
template void walk_initializer_emit_t<virbuild_walk_target>(
    codegen_context *e, const codegen_lvalue *d, cc::ast_qualified_type t,
    uint32_t init);
template uint32_t walk_label_new_t<virbuild_walk_target>(codegen_context *e);
template void walk_label_place_t<virbuild_walk_target>(codegen_context *e,
                                                       uint32_t label);
template int64_t walk_slot_permanent_t<virbuild_walk_target>(codegen_context *e,
                                                             uint64_t size,
                                                             uint32_t align);
template int64_t walk_slot_permanent_kind_t<virbuild_walk_target>(
    codegen_context *e, uint64_t size, uint32_t align, int kind);
template int64_t walk_slot_temporary_t<virbuild_walk_target>(codegen_context *e,
                                                             uint64_t size,
                                                             uint32_t align);
template walk_state *walk_state_get_t<virbuild_walk_target>(codegen_context *e);
template void walk_statement_emit_t<virbuild_walk_target>(codegen_context *e,
                                                          uint32_t n);
template bool
walk_symbol_constant_get_t<virbuild_walk_target>(codegen_context *e, uint32_t s,
                                                 codegen_value *v);
template bool walk_branch_entry_check_t<a64_walk_target>(cc::Context *c,
                                                         uint32_t n);
template bool walk_call_can_inline_t<a64_walk_target>(codegen_context *e,
                                                      uint32_t s,
                                                      uint32_t call);
template codegen_value
walk_call_inline_t<a64_walk_target>(codegen_context *e, uint32_t n, uint32_t s);
template void walk_cleanups_run_t<a64_walk_target>(codegen_context *e, int to);
template void walk_initializer_emit_t<a64_walk_target>(codegen_context *e,
                                                       const codegen_lvalue *d,
                                                       cc::ast_qualified_type t,
                                                       uint32_t init);
template uint32_t walk_label_new_t<a64_walk_target>(codegen_context *e);
template void walk_label_place_t<a64_walk_target>(codegen_context *e,
                                                  uint32_t label);
template int64_t walk_slot_permanent_t<a64_walk_target>(codegen_context *e,
                                                        uint64_t size,
                                                        uint32_t align);
template int64_t walk_slot_permanent_kind_t<a64_walk_target>(codegen_context *e,
                                                             uint64_t size,
                                                             uint32_t align,
                                                             int kind);
template int64_t walk_slot_temporary_t<a64_walk_target>(codegen_context *e,
                                                        uint64_t size,
                                                        uint32_t align);
template walk_state *walk_state_get_t<a64_walk_target>(codegen_context *e);
template void walk_statement_emit_t<a64_walk_target>(codegen_context *e,
                                                     uint32_t n);
template bool walk_symbol_constant_get_t<a64_walk_target>(codegen_context *e,
                                                          uint32_t s,
                                                          codegen_value *v);

/* what code outside the walker calls: this instantiation's target */
VPRIV __attribute__((unused)) void walk_label_place(codegen_context *e,
                                                    uint32_t label)
{
    return walk_label_place_t<x64_walk_target>(e, label);
}

VPRIV __attribute__((unused)) walk_state *walk_state_get(codegen_context *e)
{
    return walk_state_get_t<x64_walk_target>(e);
}

VPRIV __attribute__((unused)) void walk_context_free(codegen_context *e)
{
    return walk_context_free_t<x64_walk_target>(e);
}

VPRIV __attribute__((unused)) int64_t walk_slot_temporary(codegen_context *e,
                                                          uint64_t size,
                                                          uint32_t align)
{
    return walk_slot_temporary_t<x64_walk_target>(e, size, align);
}

VPRIV __attribute__((unused)) int64_t walk_slot_permanent(codegen_context *e,
                                                          uint64_t size,
                                                          uint32_t align)
{
    return walk_slot_permanent_t<x64_walk_target>(e, size, align);
}

VPRIV __attribute__((unused)) int64_t walk_slot_permanent_kind(
    codegen_context *e, uint64_t size, uint32_t align, int kind)
{
    return walk_slot_permanent_kind_t<x64_walk_target>(e, size, align, kind);
}

VPRIV __attribute__((unused)) uint32_t walk_label_new(codegen_context *e)
{
    return walk_label_new_t<x64_walk_target>(e);
}

VPRIV __attribute__((unused)) uint32_t walk_user_label_find(codegen_context *e,
                                                            uint32_t l)
{
    return walk_user_label_find_t<x64_walk_target>(e, l);
}

VPRIV __attribute__((unused)) void
walk_initializer_emit(codegen_context *e, const codegen_lvalue *d,
                      cc::ast_qualified_type t, uint32_t init)
{
    return walk_initializer_emit_t<x64_walk_target>(e, d, t, init);
}

VPRIV __attribute__((unused)) void
walk_call_slot_argument(codegen_context *e, uint32_t fn, int64_t slot)
{
    return walk_call_slot_argument_t<x64_walk_target>(e, fn, slot);
}

VPRIV __attribute__((unused)) void walk_cleanup_call(codegen_context *e,
                                                     uint32_t s)
{
    return walk_cleanup_call_t<x64_walk_target>(e, s);
}

VPRIV __attribute__((unused)) void walk_cleanups_run(codegen_context *e, int to)
{
    return walk_cleanups_run_t<x64_walk_target>(e, to);
}

VPRIV __attribute__((unused)) uint32_t walk_eh_call_node(codegen_context *e)
{
    return walk_eh_call_node_t<x64_walk_target>(e);
}

VPRIV __attribute__((unused)) bool walk_branch_entry_check(cc::Context *c,
                                                           uint32_t n)
{
    return walk_branch_entry_check_t<x64_walk_target>(c, n);
}

VPRIV __attribute__((unused)) void walk_goto_emit(codegen_context *e,
                                                  uint32_t label)
{
    return walk_goto_emit_t<x64_walk_target>(e, label);
}

VPRIV __attribute__((unused)) void walk_statement_emit(codegen_context *e,
                                                       uint32_t n)
{
    return walk_statement_emit_t<x64_walk_target>(e, n);
}

VPRIV __attribute__((unused)) bool
walk_symbol_constant_get(codegen_context *e, uint32_t s, codegen_value *v)
{
    return walk_symbol_constant_get_t<x64_walk_target>(e, s, v);
}

VPRIV __attribute__((unused)) bool
walk_call_can_inline(codegen_context *e, uint32_t s, uint32_t call)
{
    return walk_call_can_inline_t<x64_walk_target>(e, s, call);
}

VPRIV __attribute__((unused)) codegen_value walk_call_inline(codegen_context *e,
                                                             uint32_t n,
                                                             uint32_t s)
{
    return walk_call_inline_t<x64_walk_target>(e, n, s);
}

VPRIV __attribute__((unused)) void walk_function_emit(codegen_context *e,
                                                      uint32_t s)
{
    return walk_function_emit_t<x64_walk_target>(e, s);
}

VPRIV void virbuild_walk_call_slot_argument(codegen_context *e, uint32_t fn,
                                            int64_t slot)
{
    return walk_call_slot_argument_t<virbuild_walk_target>(e, fn, slot);
}

VPRIV void virbuild_walk_cleanup_call(codegen_context *e, uint32_t s)
{
    return walk_cleanup_call_t<virbuild_walk_target>(e, s);
}

VPRIV void virbuild_walk_context_free(codegen_context *e)
{
    return walk_context_free_t<virbuild_walk_target>(e);
}

VPRIV uint32_t virbuild_walk_eh_call_node(codegen_context *e)
{
    return walk_eh_call_node_t<virbuild_walk_target>(e);
}

VPRIV void virbuild_walk_function_emit(codegen_context *e, uint32_t s)
{
    return walk_function_emit_t<virbuild_walk_target>(e, s);
}

VPRIV int64_t virbuild_walk_slot_permanent(codegen_context *e, uint64_t size,
                                           uint32_t align)
{
    return walk_slot_permanent_t<virbuild_walk_target>(e, size, align);
}

VPRIV int64_t virbuild_walk_slot_temporary(codegen_context *e, uint64_t size,
                                           uint32_t align)
{
    return walk_slot_temporary_t<virbuild_walk_target>(e, size, align);
}

VPRIV uint32_t virbuild_walk_user_label_find(codegen_context *e, uint32_t l)
{
    return walk_user_label_find_t<virbuild_walk_target>(e, l);
}

VPRIV void a64w_walk_function_emit(codegen_context *e, uint32_t s)
{
    walk_function_emit_t<a64_walk_target>(e, s);
}
