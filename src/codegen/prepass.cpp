/*
 * prepass.c: what the emitter must know about a function before it generates it: which locals are
 * written and how often (register choice, constant propagation), labels, the function's size, whether
 * inlining may take it, and a few per-symbol and per-target answers.
 *
 * codegen_function_walk_ensure (called by references.c, the walker and arm64's call lowering) walks one function's
 * body once, the first time it is emitted or inlined, and publishes the result with a release store
 * (E->walked: 0 not started, 1 being walked, 2 done); a second thread spins until it is 2, so the
 * facts are immutable once visible.  Facts about non-local variables are installed before the
 * workers start and no lazy walk may update them.  codegen_function_once_flags runs before the workers and
 * VIR's inlining sizes (codegen_inline_size) are computed on first use: they decide which static
 * functions are inlined (clang's rule for one-use static functions; VIR's size model, with a recursion
 * group never inlined into itself), and the result does not depend on thread order.  The facts must stay conservative: a variable wrongly called
 * unwritten becomes a constant in the generated code.
 */
#include "common/literal.h"
#include "codegen-internal.h"
#include "common/scoped-cleanup.h"
#include "common/span.h"
#include <math.h>

/* Object alignment can exceed the C type alignment. The x86-64 SysV ABI
 * gives arrays of at least 16 bytes 16-byte alignment, unless the declaration
 * explicitly requests an alignment (matching Clang's aligned attribute). */
VPRIV uint32_t codegen_symbol_alignment(cc::Context *c, uint32_t s)
{
    const cc::sym *y = &c->syms[s];
    uint32_t a = codegen_type_alignment(c, y->ty);

    if (y->align > a)
        a = y->align;
    if (CODEGEN_IS_X64(c) && !y->align && codegen_type_is_array(c, y->ty) &&
        codegen_type_size(c, y->ty) >= 16 && a < 16)
        a = 16;
    return a;
}

/* ---------------- prepass: what the emitter needs to know before it starts ---------------- */

/* SVE values live in frame slots and go through Z and P registers only inside
   inline asm (include/arm_sve.h).  What is not lowered: a sizeless argument or
   result (the vector PCS) and operators on sizeless vectors. */
VPRIV bool codegen_target_supports_sve(cc::Context *c)
{
    uint32_t loc = 0;
    const char *what = "an SVE argument or result";

    if (c->o->target != pp::PP_LINUX_AARCH64 && c->o->target != pp::PP_DARWIN)
        return true;
    for (uint32_t i = 1; i < c->nsym && !loc; i++) {
        const cc::sym *s = &c->syms[i];
        const cc::ctype *t = T(c, s->ty);

        if (s->kind != cc::AST_SYMBOL_FUNCTION || !s->body)
            continue;
        if (KIND(c, t->base) == cc::AST_TYPE_SVE_BUILTIN)
            loc = s->loc;
        for (uint32_t j = 0; j < t->n && !loc; j++)
            if (KIND(c, c->params[t->aux + j]) == cc::AST_TYPE_SVE_BUILTIN)
                loc = s->loc;
    }
    for (uint32_t i = 1; i < c->nnode && !loc; i++) {
        const cc::node *n = &c->nodes[i];

        if (n->op == cc::AST_NODE_CALL)
            for (uint32_t j = 0; j < n->c && !loc; j++)
                if (KIND(c, N(c->lists[n->b + j])->ty) ==
                    cc::AST_TYPE_SVE_BUILTIN)
                    loc = n->loc;
        if (KIND(c, n->ty) != cc::AST_TYPE_SVE_BUILTIN)
            continue;
        if (n->op == cc::AST_NODE_CALL || n->op == cc::AST_NODE_VA_ARG)
            loc = n->loc;
        else if (n->op == cc::AST_NODE_BINARY || n->op == cc::AST_NODE_UNARY ||
                 (n->op == cc::AST_NODE_CAST && n->aux != cc::AST_CAST_NOP))
            loc = n->loc, what = "an operator on an SVE value";
    }
    if (!loc)
        return true;
    pp::diag_record_emit(
        c->p, pp::diag_record_begin(
                  c->p, pp::DIAG_LEVEL_ERROR, loc,
                  "code generation for %s is not supported yet", what));
    return false;
}

/* Linux x86 and arm64 lower bit-precise values. Keep the other targets
   explicit until their runtime precision and calling conventions are checked. */
VPRIV bool codegen_target_supports_bitint(cc::Context *c)
{
    if (PP_IS_X86_64(c->o->target) || c->o->target == pp::PP_LINUX_AARCH64)
        return true;
    for (uint32_t i = 1; i < c->nsym; i++) {
        const cc::sym *s = &c->syms[i];
        const cc::ctype *t = T(c, s->ty);
        bool bad = false;

        if (s->kind != cc::AST_SYMBOL_FUNCTION || !s->body)
            continue;
        bad = codegen_type_is_bitint(c, t->base);
        for (uint32_t j = 0; j < t->n && !bad; j++)
            bad = codegen_type_is_bitint(c, c->params[t->aux + j]);
        if (bad) {
            pp::diag_record_emit(
                c->p,
                pp::diag_record_begin(
                    c->p, pp::DIAG_LEVEL_ERROR, s->loc,
                    "_BitInt runtime ABI is not supported on this target yet"));
            return false;
        }
    }
    return true;
}

struct codegen_prepass_state {
    codegen_unit *E;
    cc::Context *c;
    uint32_t fn;    /* the function being walked */
    uint32_t nodes; /* nodes seen (inlining size) */
    int cdepth;     /* cleanup variables in scope */
    bool
        catches; /* a try block: the locals live in memory (a handler reads them where the unwinder left them) */
    int loopd;   /* loops around the node */
    uint32_t llo, lhi; /* local syms seen (lspan) */
    bool discard_param;
    uint32_t
        indexed; /* the array or pointer operand of the a[b] being walked */
    uint32_t
        borrowed; /* the address-of argument being walked, which its callee does not keep */
    bool
        record_calls; /* VIR's inlining sizes: the direct calls go to codegen_prepass_calls */
    uint32_t call_count;
};

/* the direct calls of the function being walked, until codegen_function_walk_ensure publishes them */
static _Thread_local codegen_call_edge *codegen_prepass_calls;
static _Thread_local uint32_t codegen_prepass_call_capacity;

/* a local is read or written here: count it for register allocation (8x per loop level) */
static void codegen_prepass_local_note(codegen_prepass_state *P, uint32_t s)
{
    uint32_t w = 1u << (3 * (P->loopd < 4 ? P->loopd : 4)),
             u = P->E->local_use_weights[s] + w;

    uint16_t selected;
    if (u > 65535) {
        selected = 65535;
    } else {
        selected = static_cast<uint16_t>(u);
    }
    P->E->local_use_weights[s] = static_cast<uint16_t>(selected);
    P->E->local_owner[s] = P->fn;
    if (s < P->llo)
        P->llo = s;
    if (s > P->lhi)
        P->lhi = s;
}

/* a[CONST], a a variable */
VPRIV bool codegen_expression_is_constant_index(cc::Context *c, uint32_t n)
{
    const cc::node *x = N(n);

    uint32_t b;

    if (x->op != cc::AST_NODE_INDEX || N(x->a)->op != cc::AST_NODE_CAST ||
        N(x->a)->aux != cc::AST_CAST_ARRAY_DECAY ||
        N(N(x->a)->a)->op != cc::AST_NODE_VARIABLE)
        return false;
    for (b = x->b; N(b)->op == cc::AST_NODE_CAST &&
                   codegen_type_is_integer(c, N(b)->ty) &&
                   codegen_type_is_integer(c, N(N(b)->a)->ty);
         b = N(b)->a)
        ;
    return N(b)->op == cc::AST_NODE_NUMBER && c->ipool[N(b)->a] >= 0 &&
           c->ipool[N(b)->a] < static_cast<i128>(1) << 32;
}

/* the index of a[CONST] (codegen_expression_is_constant_index) */
VPRIV uint32_t codegen_expression_constant_index(cc::Context *c, uint32_t n)
{
    uint32_t b;

    for (b = N(n)->b; N(b)->op == cc::AST_NODE_CAST; b = N(b)->a)
        ;
    return static_cast<uint32_t>(c->ipool[N(b)->a]);
}

/* va_list is a pointer (Apple), not an array of one record (AAPCS64): it can be a register variable */
static bool codegen_valist_is_scalar(cc::Context *c)
{
    return T(c, c->t_valist)->kind != cc::AST_TYPE_ARRAY;
}

/* va_list operand n is a scalar: the target's va_list is one, or n is
   Microsoft's (__builtin_ms_va_list, a char * on x86_64-linux-gnu too) */
namespace
{
bool valist_operand_is_scalar(cc::Context *c, uint32_t n)
{
    return codegen_valist_is_scalar(c) || cc::valist_is_ms(c, N(n)->ty);
}
} // namespace

static void codegen_prepass_written_mark(codegen_prepass_state *P, uint32_t n,
                                         bool addr)
{
    cc::Context *c = P->c;

    for (;;) {
        const cc::node *x = N(n);

        if (x->op == cc::AST_NODE_COMMA) {
            n = x->b; /* match the emitters' comma-lvalue addressing */
        } else if (addr && (x->op == cc::AST_NODE_PRE_INCREMENT ||
                            x->op == cc::AST_NODE_PRE_DECREMENT)) {
            n = x->a; /* &++x (C++: ++x an lvalue): x's address */
        } else if (x->op == cc::AST_NODE_MEMBER ||
                   (x->op == cc::AST_NODE_CAST &&
                    (x->aux == cc::AST_CAST_NOP ||
                     x->aux == cc::AST_CAST_ARRAY_DECAY))) {
            n = x->a;
        } else if (x->op == cc::AST_NODE_INDEX) {
            const cc::node *b = N(x->a);

            if (b->op == cc::AST_NODE_CAST &&
                b->aux == cc::AST_CAST_ARRAY_DECAY)
                n = b->a;
            else
                return;
        } else {
            break;
        }
    }
    if (N(n)->op == cc::AST_NODE_VARIABLE &&
        codegen_symbol_is_local_variable(c, N(n)->a)) {
        P->E->symbol_flags[N(n)->a] |=
            CODEGEN_SYMBOL_WRITTEN | CODEGEN_SYMBOL_ARRAY_ESCAPES,
            P->E->float_facts[N(n)->a] |= CODEGEN_FLOAT_FACT_BAD;
        if (addr && codegen_symbol_is_local_variable(P->c, N(n)->a))
            P->E->local_needs_memory[N(n)->a] = 1;
    } else if (N(n)->op == cc::AST_NODE_COMPOUND_LITERAL &&
               codegen_symbol_is_local_variable(c, N(n)->b))
        P->E->symbol_flags[N(n)->b] |= CODEGEN_SYMBOL_WRITTEN;
}

/*
 * `v = CONST` keeps v constant as long as every assignment stores the same
 * value and the initializer agrees (clang -O2 propagates it: the kernel's
 * `bool enable_scs = false; ... if (x) enable_scs = false;` guards references
 * to symbols that do not exist).
 */
/* a floating local's write: fabs(...) is >= 0 or NaN, a constant is what it is */
static void codegen_prepass_float_write_note(codegen_prepass_state *P,
                                             uint32_t s, uint32_t rhs)
{
    cc::Context *c = P->c;
    uint8_t *f = &P->E->float_facts[s], k = CODEGEN_FLOAT_FACT_BAD;
    uint32_t ref, callee;
    cc::Value cv;

    if (!codegen_type_is_float(c, c->syms[s].ty) ||
        !codegen_symbol_is_local_variable(c, s))
        return;
    while (N(rhs)->op == cc::AST_NODE_CAST &&
           codegen_type_is_float(c, N(rhs)->ty) &&
           codegen_type_is_float(c, N(N(rhs)->a)->ty) &&
           codegen_type_size(c, N(rhs)->ty) >=
               codegen_type_size(c, N(N(rhs)->a)->ty))
        rhs = N(rhs)->a;
    if (cc::eval(c, rhs, &cv) &&
        (cv.kind == cc::CC_VALUE_FLOAT || cv.kind == cc::CC_VALUE_INTEGER)) {
        double v;
        if (cv.kind == cc::CC_VALUE_FLOAT) {
            v = cv.f;
        } else {
            v = static_cast<double>(cv.i);
        }

        if (cv.kind == cc::CC_VALUE_FLOAT &&
            cv.ld) /* f may be 0 or inf where q is not */
        {
            if (cv.q == 0) {
                k = static_cast<uint8_t>(CODEGEN_FLOAT_FACT_NONNEGATIVE |
                                         CODEGEN_FLOAT_FACT_ZERO);
            } else if (!(cv.q >> 127) &&
                       (cv.q << 1) <= (static_cast<u128>(0x7fff) << 113)) {
                k = CODEGEN_FLOAT_FACT_NONNEGATIVE;
            } else {
                k = 0;
            }
        } else {
            if (v == 0 && !signbit(v)) {
                k = static_cast<uint8_t>(CODEGEN_FLOAT_FACT_NONNEGATIVE |
                                         CODEGEN_FLOAT_FACT_ZERO);
            } else if (v >= 0) {
                k = CODEGEN_FLOAT_FACT_NONNEGATIVE;
            } else {
                k = 0;
            }
        }
    } else if (N(rhs)->op == cc::AST_NODE_COMMA &&
               (N(rhs)->aux & cc::AST_NODE_COMMA_FP_NONNEGATIVE)) {
        k = CODEGEN_FLOAT_FACT_NONNEGATIVE;
    } else if (N(rhs)->op == cc::AST_NODE_CALL &&
               (callee = codegen_call_direct_callee(c, N(rhs)->a, &ref))) {
        const cc::sym *fn = &c->syms[callee];
        const cc::ctype *ft = T(c, fn->ty);
        int want = CODEGEN_IDENTIFIER_IS(fn->name, "fabs") ? cc::AST_TYPE_DOUBLE
                   : CODEGEN_IDENTIFIER_IS(fn->name, "fabsf")
                       ? cc::AST_TYPE_FLOAT
                       : -1;
        bool enabled = !P->E->options->no_builtin;
        /* The per-name option table belongs to the front end; conservatively
		   avoid library facts whenever any named builtin was disabled. */
        for (auto disabled_builtin : P->E->options->disabled_builtins)
            if (disabled_builtin)
                enabled = false;
        if (enabled && want >= 0 && (fn->flags & cc::AST_SYMBOL_FLAG_GLOBAL) &&
            fn->sc != cc::AST_STORAGE_STATIC &&
            !codegen_symbol_attributes(c, callee)->asmname &&
            ft->kind == cc::AST_TYPE_FUNCTION && KIND(c, ft->base) == want &&
            ft->n == 1 && KIND(c, c->params[ft->aux]) == want)
            k = CODEGEN_FLOAT_FACT_NONNEGATIVE;
    }
    uint8_t selected;
    if (*f & CODEGEN_FLOAT_FACT_SEEN) {
        selected = static_cast<uint8_t>(
            (*f & ~(CODEGEN_FLOAT_FACT_NONNEGATIVE | CODEGEN_FLOAT_FACT_ZERO)) |
            (*f & k &
             (CODEGEN_FLOAT_FACT_NONNEGATIVE | CODEGEN_FLOAT_FACT_ZERO)) |
            (k & CODEGEN_FLOAT_FACT_BAD));
    } else {
        selected = static_cast<uint8_t>(*f | CODEGEN_FLOAT_FACT_SEEN | k);
    }
    *f = static_cast<uint8_t>(selected);
}

static void codegen_prepass_assignment_note(codegen_prepass_state *P,
                                            uint32_t s, uint32_t rhs)
{
    cc::Context *c = P->c;
    codegen_unit *E = P->E;
    cc::Value cv;

    if (!codegen_symbol_is_local_variable(c, s) ||
        (E->symbol_flags[s] & CODEGEN_SYMBOL_WRITTEN))
        return;
    if (!codegen_type_is_integer(c, c->syms[s].ty) || !cc::eval(c, rhs, &cv) ||
        cv.kind != cc::CC_VALUE_INTEGER) {
        E->symbol_flags[s] |= CODEGEN_SYMBOL_WRITTEN;
        return;
    }
    cv.i = codegen_integer_truncate(c, cv.i, c->syms[s].ty);
    if (!(E->symbol_flags[s] & CODEGEN_SYMBOL_CONSTANT_WRITTEN)) {
        E->symbol_flags[s] |= CODEGEN_SYMBOL_CONSTANT_WRITTEN;
        E->constant_written_values[s] = cv.i;
    } else if (E->constant_written_values[s] != cv.i) {
        E->symbol_flags[s] |= CODEGEN_SYMBOL_CONSTANT_MULTIPLE;
    }
}

/*
 * Per function, 1 when the TU names it exactly once and that is the callee of a
 * call: a static function clang -O2 inlines whatever its size (its only copy).
 * Every node counts, unevaluated ones and those of functions never emitted too,
 * so a count only errs high (no inlining).
 */
VPRIV uint8_t *codegen_function_once_flags(cc::Context *c)
{
    uint8_t *r = static_cast<uint8_t *>(
        calloc(static_cast<size_t>(c->nsym) + 64,
               1)); /* refs in bits 0-1, calls in 2-3 (saturating) */

    if (!r)
        return nullptr;
    for (uint32_t n = 1; n < c->nnode; n++) {
        const cc::node *x = &c->nodes[n];
        uint32_t s;

        if (x->op == cc::AST_NODE_VARIABLE) {
            s = x->a;
            if (s < c->nsym && c->syms[s].kind == cc::AST_SYMBOL_FUNCTION &&
                ((r[s = codegen_symbol_canonical(c, s)] & 3) != 3))
                r[s]++;
        } else if (x->op == cc::AST_NODE_CALL) {
            const cc::node *f = &c->nodes[x->a];

            while (f->op == cc::AST_NODE_CAST &&
                   (f->aux == cc::AST_CAST_FUNCTION_DECAY ||
                    f->aux == cc::AST_CAST_NOP ||
                    f->aux == cc::AST_CAST_POINTER_TO_POINTER))
                f = &c->nodes[f->a];
            if (f->op == cc::AST_NODE_VARIABLE && f->a < c->nsym &&
                c->syms[f->a].kind == cc::AST_SYMBOL_FUNCTION &&
                ((r[s = codegen_symbol_canonical(c, f->a)] >> 2) != 3))
                r[s] += 4;
        }
    }
    for (auto &entry : common::vspan(r, c->nsym))
        entry =
            entry == (1 | 4); /* (bit 1: calls setjmp, set by the prepass) */
    return r;
}

/* Shared with the walker: literal control arguments can specialize a copy. */
VPRIV bool codegen_inline_has_constant_argument(const codegen_unit *E,
                                                cc::Context *c, uint32_t callee,
                                                uint32_t call)
{
    if (!call)
        return false;
    const cc::node *site = N(call), *body = N(c->syms[callee].body);
    for (uint32_t k = 0; k < site->c && k < body->aux; k++) {
        if (!E->inline_parameter_reads[c->lists[body->a + k]])
            continue;
        uint32_t a = c->lists[site->b + k];
        cc::Value cv;
        if (!cc::eval(c, a, &cv))
            continue;
        if (cv.kind == cc::CC_VALUE_INTEGER &&
            codegen_type_is_integer(c, N(a)->ty))
            return true;
        if (cv.kind == cc::CC_VALUE_ADDRESS && !cv.i && !cv.sym && !cv.str &&
            !cv.label && !cv.sublabel)
            return true;
    }
    return false;
}

/* s's automatic locals take more than inline_frame_max bytes: each
   caller that inlined it would carry that storage for its whole frame (V8's
   BuildAdaptor: a 128 KiB buffer).  clang inlines such a callee when its cost
   allows; gcc bounds the frame's growth (large-stack-frame); vcc keeps the
   call. */
VPRIV bool codegen::inline_frame_too_large(codegen_unit *E, cc::Context *c,
                                           uint32_t s)
{
    uint64_t bytes = 0;

    codegen_function_walk_ensure(E, c, s);
    uint32_t lo = E->function_local_span[2 * s],
             hi = E->function_local_span[2 * s + 1];
    for (uint32_t l = lo; l <= hi && l < c->nsym; l++) {
        const cc::sym *y = &c->syms[l];

        if (E->local_owner[l] != s || y->kind != cc::AST_SYMBOL_VARIABLE ||
            y->sc == cc::AST_STORAGE_STATIC ||
            y->sc == cc::AST_STORAGE_EXTERN ||
            y->sc == cc::AST_STORAGE_TYPEDEF ||
            codegen_type_is_variably_modified(c, y->ty))
            continue;
        bytes += codegen_type_size(c, y->ty);
        if (bytes > codegen::inline_frame_max)
            return true;
    }
    return false;
}

/* VIR could inline a call to s, its size aside (walk_call_can_inline's other rules, conservatively) */
VPRIV bool codegen_inline_is_candidate(codegen_unit *E, cc::Context *c,
                                       uint32_t s)
{
    const cc::sym *y = &c->syms[s];
    const cc::ctype *ft;

    if (y->kind != cc::AST_SYMBOL_FUNCTION ||
        !(y->flags & cc::AST_SYMBOL_FLAG_DEFINED) || !y->body)
        return false;
    ft = T(c, y->ty);
    if ((ft->flags &
         (cc::AST_TYPE_FLAG_VARIADIC | cc::AST_TYPE_FLAG_NO_PROTOTYPE)) ||
        N(y->body)->aux > 64 ||
        (E->symbol_flags[s] & CODEGEN_SYMBOL_NO_INLINE) || (E->once[s] & 2))
        return false;
    if (y->flags & cc::AST_SYMBOL_FLAG_ALWAYS_INLINE)
        return true;
    if (codegen::inline_frame_too_large(E, c, s))
        return false;
    /* an external function too, as clang: this unit's definition is the one
     * called unless it is weak */
    return !(y->flags &
             (cc::AST_SYMBOL_FLAG_NOINLINE | cc::AST_SYMBOL_FLAG_WEAK));
}

/*
 * VIR's inlining sizes, bottom-up as LLVM's inliner: inline_sizes[s] is s's AST nodes
 * plus the size of each callee it inlines (one whose size is at most
 * WALK_INLINE_VIR_MAX, or always_inline), so a copy of s costs inline_sizes[s] however
 * deep its callees inline.  A recursion group (Tarjan over the direct calls) does not
 * inline into itself, which keeps the sizes defined.
 *
 * They are computed on first use, from the function asked about: the search
 * walks (prepass) only the functions it reaches, not every function of the unit
 * (most are header inlines nobody calls).  A function's size and group depend
 * only on the functions it reaches, which a search from anywhere finds the same,
 * so the walker's choices do not depend on which thread asks first.  Group ids
 * (the root of the group) do depend on the order; they are only compared.  The
 * searches share Tarjan's numbering (a finished group stays finished) under
 * inline_size_mutex; inline_sized publishes a function's result.
 */
static bool codegen_inline_search_walks(cc::Context *c, uint32_t s)
{
    return c->syms[s].kind == cc::AST_SYMBOL_FUNCTION && c->syms[s].body &&
           (c->syms[s].flags & cc::AST_SYMBOL_FLAG_DEFINED) &&
           codegen_symbol_canonical(c, s) == s;
}

VPRIV void codegen_inline_sizes_init(codegen_unit *E, cc::Context *c,
                                     void *edge_space)
{
    size_t n = static_cast<size_t>(c->nsym) + 64;

    E->inline_parameter_reads = static_cast<uint8_t *>(calloc(n, 1));
    E->call_edge_offsets = static_cast<uint32_t *>(calloc(n, 4));
    E->call_edge_counts = static_cast<uint32_t *>(calloc(n, 4));
    E->recursion_groups = static_cast<uint32_t *>(calloc(n, 4));
    E->inline_sizes = static_cast<uint16_t *>(calloc(n, 2));
    E->inline_sized = static_cast<std::atomic<uint8_t> *>(calloc(n, 1));
    if (!E->inline_parameter_reads || !E->call_edge_offsets ||
        !E->call_edge_counts || !E->recursion_groups || !E->inline_sizes ||
        !E->inline_sized)
        common::out_of_memory();
    E->call_edges = static_cast<codegen_call_edge *>(edge_space);
    E->call_edge_count = 0;
    pthread_mutex_init(&E->call_edge_mutex, nullptr);
    pthread_mutex_init(&E->inline_size_mutex, nullptr);
}

VPRIV void codegen_inline_sizes_free(codegen_unit *E)
{
    if (!E->inline_sizes)
        return;
    free(E->inline_parameter_reads), free(E->call_edge_offsets),
        free(E->call_edge_counts), free(E->recursion_groups);
    free(E->inline_sizes), free(static_cast<void *>(E->inline_sized));
    free(E->inline_search.index), free(E->inline_search.low),
        free(E->inline_search.stack), free(E->inline_search.calls);
    free(E->inline_search.next), free(E->inline_search.on_stack);
    pthread_mutex_destroy(&E->call_edge_mutex);
    pthread_mutex_destroy(&E->inline_size_mutex);
    E->inline_parameter_reads = nullptr;
    E->call_edge_offsets = E->call_edge_counts = E->recursion_groups = nullptr;
    E->inline_sizes = nullptr;
    E->inline_sized = nullptr;
    memset(&E->inline_search, 0, sizeof E->inline_search);
}

/* a function the search reaches: walked (its calls recorded), numbered, on the stacks */
static void codegen_inline_search_visit(codegen_unit *E, cc::Context *c,
                                        uint32_t w, uint32_t *csp, uint32_t *sp)
{
    codegen_inline_search_state *G = &E->inline_search;

    if (codegen_inline_search_walks(c, w))
        codegen_function_walk_ensure(E, c, w);
    G->calls[*csp] = w, G->next[(*csp)++] = 0;
    G->index[w] = G->low[w] = ++G->count, G->stack[(*sp)++] = w,
    G->on_stack[w] = 1;
}

/* Tarjan, iterative, from r; a group is finished callees first, so its sizes are computed there */
static void codegen_inline_search(codegen_unit *E, cc::Context *c, uint32_t r)
{
    codegen_inline_search_state *G = &E->inline_search;
    uint32_t sp = 0, csp = 0, lim = WALK_INLINE_VIR_MAX;

    if (!G->index) {
        size_t n = static_cast<size_t>(c->nsym) + 64;

        G->index = static_cast<uint32_t *>(calloc(n, 4)),
        G->low = static_cast<uint32_t *>(calloc(n, 4)),
        G->stack = static_cast<uint32_t *>(malloc(n * 4));
        G->calls = static_cast<uint32_t *>(malloc(n * 4)),
        G->next = static_cast<uint32_t *>(malloc(n * 4)),
        G->on_stack = static_cast<uint8_t *>(calloc(n, 1));
        if (!G->index || !G->low || !G->stack || !G->calls || !G->next ||
            !G->on_stack)
            common::out_of_memory();
    }
    if (G->index[r])
        return;
    codegen_inline_search_visit(E, c, r, &csp, &sp);
    while (csp) {
        uint32_t v = G->calls[csp - 1];

        if (G->next[csp - 1] < E->call_edge_counts[v]) {
            uint32_t w =
                E->call_edges[E->call_edge_offsets[v] + G->next[csp - 1]++]
                    .callee;

            if (!G->index[w])
                codegen_inline_search_visit(E, c, w, &csp, &sp);
            else if (G->on_stack[w] && G->index[w] < G->low[v])
                G->low[v] = G->index[w];
            continue;
        }
        csp--;
        if (csp && G->low[v] < G->low[G->calls[csp - 1]])
            G->low[G->calls[csp - 1]] = G->low[v];
        if (G->low[v] != G->index[v])
            continue;
        /* v roots a group: pop it, then sizes (the group's callees outside it are done) */
        uint32_t top = sp;

        do
            E->recursion_groups[G->stack[--sp]] = v,
            G->on_stack[G->stack[sp]] = 0;
        while (G->stack[sp] != v);
        for (uint32_t k = sp; k < top; k++) {
            uint32_t s = G->stack[k], z = codegen_inline_search_walks(c, s)
                                              ? E->function_node_counts[s]
                                              : 0;

            for (uint32_t j = 0; j < E->call_edge_counts[s]; j++) {
                codegen_call_edge edge =
                    E->call_edges[E->call_edge_offsets[s] + j];
                uint32_t t = edge.callee;

                if (E->recursion_groups[t] == v ||
                    !codegen_inline_is_candidate(E, c, t))
                    continue;
                bool take =
                    c->syms[t].flags & cc::AST_SYMBOL_FLAG_ALWAYS_INLINE;
                if (!take) {
                    bool once =
                        (E->once[t] & 1) &&
                        c->syms[t].sc == cc::AST_STORAGE_STATIC &&
                        !codegen_symbol_attributes(c, t)->used &&
                        E->function_node_counts[s] <= WALK_INLINE_ONCE_MAX;
                    if (once) {
                        take =
                            E->function_node_counts[t] <= WALK_INLINE_ONCE_MAX;
                    } else {
                        take = E->inline_sizes[t] <= lim ||
                               (E->inline_sizes[t] <=
                                    lim * WALK_INLINE_CONSTANT_FACTOR &&
                                codegen_inline_has_constant_argument(
                                    E, c, t, edge.call));
                    }
                }
                if (take) {
                    if (z >= 65535u - E->inline_sizes[t]) {
                        z = 65535u;
                    } else {
                        z = z + E->inline_sizes[t];
                    }
                }
            }
            if (z > 65535) {
                E->inline_sizes[s] = 65535;
            } else {
                E->inline_sizes[s] = static_cast<uint16_t>(z);
            }
        }
        for (uint32_t k = sp; k < top; k++)
            std::atomic_store_explicit(&E->inline_sized[G->stack[k]], 1,
                                       std::memory_order_release);
    }
}

static void codegen_inline_sizes_ensure(codegen_unit *E, cc::Context *c,
                                        uint32_t s)
{
    if (std::atomic_load_explicit(&E->inline_sized[s],
                                  std::memory_order_acquire)) [[likely]]
        return;
    VLOCK(E->inline_size_mutex);
    codegen_inline_search(E, c, s);
}

VPRIV uint32_t codegen_inline_size(codegen_unit *E, cc::Context *c, uint32_t s)
{
    codegen_inline_sizes_ensure(E, c, s);
    return E->inline_sizes[s];
}

VPRIV uint32_t codegen_recursion_group(codegen_unit *E, cc::Context *c,
                                       uint32_t s)
{
    codegen_inline_sizes_ensure(E, c, s);
    return E->recursion_groups[s];
}

/*
 * The prepass runs per function, the first time a function is emitted or
 * inlined: most of a TU's functions are header inlines nobody uses.  The
 * facts it records (writes to params and locals, labels) belong to that
 * function alone, so one walk per function is all that is needed. Nonlocal
 * variables have conservative immutable facts installed before workers start;
 * no lazy walk may update them.
 */
static int codegen_prepass_node_walk(codegen_prepass_state *P, uint32_t n);

VPRIV void codegen_function_walk_ensure(codegen_unit *E, cc::Context *c,
                                        uint32_t s)
{
    uint8_t st =
        std::atomic_load_explicit(&E->walked[s], std::memory_order_acquire);

    if (st == 2) [[likely]]
        return;
    st = 0;
    if (std::atomic_compare_exchange_strong(&E->walked[s], &st, 1)) {
        codegen_prepass_state P = {.E = E,
                                   .c = c,
                                   .fn = s,
                                   .llo = UINT32_MAX,
                                   .record_calls =
                                       E->inline_sizes &&
                                       codegen_inline_search_walks(c, s)};
        double t;
        if (E->stats) {
            t = codegen_clock_seconds();
        } else {
            t = 0;
        }
        const cc::node *b = &c->nodes[c->syms[s].body];

        for (uint32_t i = 0; i < b->aux; i++) { /* params, used or not */
            codegen_prepass_local_note(&P, c->lists[b->a + i]);
            /* a parameter's incoming value is a write of any value: the
               writes seen say nothing of it */
            E->float_facts[c->lists[b->a + i]] |= CODEGEN_FLOAT_FACT_BAD;
        }
        codegen_prepass_node_walk(&P, c->syms[s].body);
        if (P.catches) /* (the allocators know no edge from a call to a landing pad) */
            for (uint32_t l = P.llo; l <= P.lhi && l < c->nsym; l++)
                if (E->local_owner[l] == s)
                    E->local_needs_memory[l] = 1;
        E->function_local_span[2 * s] = P.llo,
                                   E->function_local_span[2 * s + 1] = P.lhi;
        if (P.nodes > 65535) {
            E->function_node_counts[s] = 65535;
        } else {
            E->function_node_counts[s] = static_cast<uint16_t>(P.nodes);
        }
        if (P.call_count) { /* (a search reads them once walked[s] is 2) */
            uint32_t k;

            {
                VLOCK(E->call_edge_mutex);
                k = E->call_edge_count;
                E->call_edge_count += P.call_count;
            }
            memcpy(E->call_edges + k, codegen_prepass_calls,
                   static_cast<size_t>(P.call_count) * sizeof *E->call_edges);
            E->call_edge_offsets[s] = k, E->call_edge_counts[s] = P.call_count;
        }
        if (E->stats)
            E->walk_nanoseconds +=
                static_cast<uint64_t>((codegen_clock_seconds() - t) * 1e9),
                E->walk_total++;
        std::atomic_store_explicit(&E->walked[s], 2, std::memory_order_release);
        return;
    }
    while (std::atomic_load_explicit(&E->walked[s],
                                     std::memory_order_acquire) != 2)
        ; /* another thread is walking it: a few microseconds */
}

/* a static initializer takes a label's address (&&l, &&l - &&m, { &&l }) */
static bool codegen_initializer_has_label_address(cc::Context *c, uint32_t n)
{
    const cc::node *x;

    if (!n)
        return false;
    x = N(n);
    switch (x->op) {
    case cc::AST_NODE_LABEL_ADDRESS:
        return true;
    case cc::AST_NODE_INITIALIZER:
        for (uint32_t i = 0; i < x->c;
             i++) /* the layout codegen_expression_has_side_effects() reads */
        {
            uint32_t selected;
            if (x->aux == 1) {
                selected = c->lists[x->b + 3 * i + 2];
            } else {
                selected = c->lists[x->b + i];
            }
            if (codegen_initializer_has_label_address(c, selected))
                return true;
        }
        return false;
    case cc::AST_NODE_CAST:
    case cc::AST_NODE_ADDRESS:
    case cc::AST_NODE_UNARY:
        return codegen_initializer_has_label_address(c, x->a);
    case cc::AST_NODE_BINARY:
        return codegen_initializer_has_label_address(c, x->a) ||
               codegen_initializer_has_label_address(c, x->b);
    default:
        return false;
    }
}

/* walks every node; returns whether it contains a label (or case) */
/* the object the lvalue (or array) n designates is not in this function's frame: static
   storage, or reached through a pointer, whose making is noted where it happens */
VPRIV bool codegen_prepass_lvalue_is_outside_frame(cc::Context *c, uint32_t n)
{
    for (;;) {
        const cc::node *x = N(n);

        switch (x->op) {
        case cc::AST_NODE_VARIABLE:
            return !codegen_symbol_is_local_variable(c, x->a) ||
                   c->syms[x->a].sc == cc::AST_STORAGE_STATIC ||
                   c->syms[x->a].sc == cc::AST_STORAGE_EXTERN;
        case cc::AST_NODE_STRING:
        case cc::AST_NODE_DEREFERENCE:
            return true;
        case cc::AST_NODE_MEMBER:
            n = x->a;
            break;
        case cc::AST_NODE_COMMA:
            n = x->b;
            break;
        case cc::AST_NODE_INDEX:
            if (N(x->a)->op != cc::AST_NODE_CAST ||
                N(x->a)->aux != cc::AST_CAST_ARRAY_DECAY)
                return true;
            n = N(x->a)->a;
            break;
        default: /* a compound literal, a call's result, ... */
            return false;
        }
    }
}

static void codegen_prepass_frame_exposed(codegen_prepass_state *P)
{
    P->E->node_flags[P->c->syms[P->fn].body] |= CODEGEN_NODE_FRAME_EXPOSED;
}

static void codegen_prepass_address_note(codegen_prepass_state *P, uint32_t n)
{
    if (!codegen_prepass_lvalue_is_outside_frame(P->c, n))
        codegen_prepass_frame_exposed(P);
}

static int codegen_prepass_node_walk(codegen_prepass_state *P, uint32_t n)
{
    cc::Context *c = P->c;
    const cc::node *x;
    int lab = 0;

    if (!n)
        return false;
    x = N(n);
    P->nodes++;
    if (x->op == cc::AST_NODE_CALL_INTO)
        codegen_prepass_address_note(P, x->a);
    if (x->op == cc::AST_NODE_ASM)
        codegen_prepass_frame_exposed(P);
    switch (x->op) {
    case cc::AST_NODE_VARIABLE:
        if (P->E->inline_parameter_reads && !P->discard_param &&
            (c->syms[x->a].flags & cc::AST_SYMBOL_FLAG_PARAMETER))
            P->E->inline_parameter_reads[x->a] = 1;
        /* locals belong to this walk alone (globals' flags are shared between threads) */
        if (codegen_symbol_is_local_variable(c, x->a)) {
            P->E->symbol_flags[x->a] |= CODEGEN_SYMBOL_USED;
            codegen_prepass_local_note(P, x->a);
        } else {
            const cc::sym *y = &c->syms[x->a];

            /* a static local holding a label address: the function has one copy */
            if (y->kind == cc::AST_SYMBOL_VARIABLE &&
                y->sc == cc::AST_STORAGE_STATIC &&
                !(y->flags & cc::AST_SYMBOL_FLAG_GLOBAL) && y->body &&
                codegen_initializer_has_label_address(c, y->body))
                P->E->symbol_flags[P->fn] |= CODEGEN_SYMBOL_NO_INLINE;
        }
        return false;
    case cc::AST_NODE_NUMBER:
    case cc::AST_NODE_BITINT_NUMBER:
    case cc::AST_NODE_FLOAT_NUMBER:
    case cc::AST_NODE_STRING:
    case cc::AST_NODE_ZERO:
        return false;
    case cc::AST_NODE_SIZEOF_VLA:
        lab = codegen_prepass_node_walk(P, x->a);
        for (cc::ast_qualified_type t = x->b; codegen_type_is_array(c, t);
             t = T(c, t)->base)
            if ((T(c, t)->flags & cc::AST_TYPE_FLAG_VLA) && T(c, t)->n)
                lab |= codegen_prepass_node_walk(P, T(c, t)->n);
        break;
    case cc::AST_NODE_LABEL_ADDRESS:
        P->E->label_flags[x->a] |=
            CODEGEN_LABEL_REFERENCED | CODEGEN_LABEL_BACKWARD;
        P->E->node_flags[c->syms[P->fn].body] |= CODEGEN_NODE_LABEL_ADDRESS;
        return false;
    case cc::
        AST_NODE_VA_ARG: /* va_arg reads and advances a scalar va_list through its address */
        if (valist_operand_is_scalar(c, x->a))
            codegen_prepass_written_mark(P, x->a, true);
        lab = codegen_prepass_node_walk(P, x->a);
        break;
    case cc::AST_NODE_MEMBER:
    case cc::AST_NODE_DEREFERENCE:
    case cc::AST_NODE_UNARY:
        lab = codegen_prepass_node_walk(P, x->a);
        break;
    case cc::AST_NODE_CAST: {
        if (x->aux == cc::AST_CAST_ARRAY_DECAY ||
            (x->aux == cc::AST_CAST_BIT_CAST &&
             (N(x->a)->flags & cc::AST_NODE_FLAG_LVALUE)))
            codegen_prepass_written_mark(P, x->a, true);
        /* (an array or vector only indexed here hands its address to no one) */
        if ((x->aux == cc::AST_CAST_ARRAY_DECAY ||
             x->aux == cc::AST_CAST_VECTOR_ADDRESS) &&
            n != P->indexed && n != P->borrowed)
            codegen_prepass_address_note(P, x->a);
        bool saved = P->discard_param;
        if (KIND(c, x->ty) == cc::AST_TYPE_VOID) {
            uint32_t a = x->a;
            while (N(a)->op == cc::AST_NODE_CAST)
                a = N(a)->a;
            if (N(a)->op == cc::AST_NODE_VARIABLE &&
                (c->syms[N(a)->a].flags & cc::AST_SYMBOL_FLAG_PARAMETER))
                P->discard_param = true;
        }
        lab = codegen_prepass_node_walk(P, x->a);
        P->discard_param = saved;
        break;
    }
    case cc::AST_NODE_ADDRESS:
        codegen_prepass_written_mark(P, x->a, true);
        if (n != P->borrowed)
            codegen_prepass_address_note(P, x->a);
        lab = codegen_prepass_node_walk(P, x->a);
        break;
    case cc::AST_NODE_PRE_INCREMENT:
    case cc::AST_NODE_PRE_DECREMENT:
    case cc::AST_NODE_POST_INCREMENT:
    case cc::AST_NODE_POST_DECREMENT:
        codegen_prepass_written_mark(P, x->a, false);
        lab = codegen_prepass_node_walk(P, x->a);
        break;
    case cc::AST_NODE_ASSIGN:
        if (!x->aux && N(x->a)->op == cc::AST_NODE_VARIABLE)
            codegen_prepass_assignment_note(P, N(x->a)->a, x->b),
                codegen_prepass_float_write_note(P, N(x->a)->a, x->b);
        else if (!x->aux && codegen_expression_is_constant_index(c, x->a)) {
            uint32_t s = N(N(N(x->a)->a)->a)->a;

            if (codegen_symbol_is_local_variable(c, s))
                P->E->symbol_flags[s] |= CODEGEN_SYMBOL_WRITTEN;
        } else
            codegen_prepass_written_mark(P, x->a, false);
        lab = codegen_prepass_node_walk(P, x->a) |
              codegen_prepass_node_walk(P, x->b);
        break;
    case cc::AST_NODE_INDEX:
        if (codegen_expression_is_constant_index(c, n)) {
            /* a[CONST]: the array does not escape here */
            lab = codegen_prepass_node_walk(P, N(x->a)->a) |
                  codegen_prepass_node_walk(P, x->b);
            break;
        }
        P->indexed = x->a;
        __attribute__((fallthrough));
    case cc::AST_NODE_CALL_INTO:
    case cc::AST_NODE_BINARY:
    case cc::AST_NODE_LOGICAL_AND:
    case cc::AST_NODE_LOGICAL_OR:
    case cc::AST_NODE_COMMA:
    case cc::AST_NODE_COMPLEX:
        lab = codegen_prepass_node_walk(P, x->a) |
              codegen_prepass_node_walk(P, x->b);
        break;
    case cc::AST_NODE_CONDITIONAL:
        lab = codegen_prepass_node_walk(P, x->a) |
              codegen_prepass_node_walk(P, x->b) |
              codegen_prepass_node_walk(P, x->c);
        break;
    case cc::AST_NODE_CALL: {
        uint32_t ref, callee = codegen_call_direct_callee(c, x->a, &ref);

        /* a musttail call is a jump out of its own function only */
        if (x->aux == cc::AST_CALL_MUSTTAIL)
            P->E->symbol_flags[P->fn] |= CODEGEN_SYMBOL_NO_INLINE;

        if (callee &&
            ((codegen_symbol_attributes(c, callee)->flags &
              CC_ATTRIBUTE_FLAG_TAIL_RETURNS_TWICE) ||
             CODEGEN_IDENTIFIER_IS(c->syms[callee].name, "setjmp") ||
             CODEGEN_IDENTIFIER_IS(c->syms[callee].name, "_setjmp") ||
             CODEGEN_IDENTIFIER_IS(c->syms[callee].name, "sigsetjmp") ||
             CODEGEN_IDENTIFIER_IS(c->syms[callee].name, "__sigsetjmp"))) {
            codegen_prepass_frame_exposed(P);
            P->E->node_flags[c->syms[P->fn].body] |= CODEGEN_NODE_CALLS_SETJMP;
        }
        if (callee && codegen_symbol_attributes(c, callee)->error_fn)
            P->E->symbol_flags[P->fn] |= CODEGEN_SYMBOL_MUST_FOLD;
        /* VIR: a function calling setjmp is not inlined (as LLVM): the caller's promoted
		   locals would take their values at the setjmp after a longjmp */
        if (callee && P->E->once &&
            ((codegen_symbol_attributes(c, callee)->flags &
              CC_ATTRIBUTE_FLAG_TAIL_RETURNS_TWICE) ||
             CODEGEN_IDENTIFIER_IS(c->syms[callee].name, "setjmp") ||
             CODEGEN_IDENTIFIER_IS(c->syms[callee].name, "_setjmp") ||
             CODEGEN_IDENTIFIER_IS(c->syms[callee].name, "sigsetjmp") ||
             CODEGEN_IDENTIFIER_IS(c->syms[callee].name, "__sigsetjmp")))
            P->E->once[P->fn] |= 2;
        if (callee && P->record_calls) {
            if (P->call_count == codegen_prepass_call_capacity) {
                uint32_t selected;
                if (codegen_prepass_call_capacity) {
                    selected = 2 * codegen_prepass_call_capacity;
                } else {
                    selected = 1024;
                }
                codegen_call_edge *g = static_cast<codegen_call_edge *>(
                    realloc(codegen_prepass_calls,
                            static_cast<size_t>(codegen_prepass_call_capacity =
                                                    selected) *
                                sizeof *g));

                if (!g)
                    common::out_of_memory();
                codegen_prepass_calls = g;
            }
            codegen_prepass_calls[P->call_count++] = VCC_LITERAL(
                codegen_call_edge, codegen_symbol_canonical(c, callee), n);
        }
        lab = codegen_prepass_node_walk(P, x->a);
    }
        __attribute__((fallthrough));
    case cc::AST_NODE_BUILTIN:
        if (x->op == cc::AST_NODE_BUILTIN &&
            (x->aux == cc::CC_BUILTIN_ALLOCA ||
             x->aux == cc::CC_BUILTIN_ALLOCA_UNINITIALIZED))
            P->E->node_flags[c->syms[P->fn].body] |= CODEGEN_NODE_HAS_ALLOCA;
        if (x->op == cc::AST_NODE_BUILTIN && x->aux == cc::CC_BUILTIN_SETJMP)
            P->E->node_flags[c->syms[P->fn].body] |=
                CODEGEN_NODE_CALLS_SETJMP | CODEGEN_NODE_BUILTIN_SETJMP;
        if (x->op == cc::AST_NODE_BUILTIN &&
            (x->aux == cc::CC_BUILTIN_ALLOCA ||
             x->aux == cc::CC_BUILTIN_ALLOCA_UNINITIALIZED ||
             x->aux == cc::CC_BUILTIN_SETJMP ||
             x->aux == cc::CC_BUILTIN_FRAME_ADDRESS ||
             x->aux == cc::CC_BUILTIN_VA_START))
            codegen_prepass_frame_exposed(P);
        for (uint32_t i = 0; i < x->c; i++) {
            uint32_t a = c->lists[x->b + i], ref;

            if (x->op == cc::AST_NODE_CALL) {
                uint32_t to = codegen_call_direct_callee(c, x->a, &ref);

                if (to)
                    P->borrowed =
                        em_argument_borrowed(c, P->E->borrow_serial, to, i, a);
            }
            lab |= codegen_prepass_node_walk(P, a);
        }
        /*
		 * The va builtins take their va_lists' addresses (Apple's char *
		 * could otherwise be a register variable): every operand.
		 */
        if (x->op == cc::AST_NODE_BUILTIN &&
            (x->aux == cc::CC_BUILTIN_VA_START ||
             x->aux == cc::CC_BUILTIN_VA_COPY ||
             x->aux == cc::CC_BUILTIN_VA_END))
            for (uint32_t i = 0;
                 i < x->c && i < (x->aux == cc::CC_BUILTIN_VA_COPY ? 2u : 1u);
                 i++)
                if ((i == 0 && x->aux != cc::CC_BUILTIN_VA_END) ||
                    valist_operand_is_scalar(c, c->lists[x->b + i]))
                    codegen_prepass_written_mark(P, c->lists[x->b + i], true);
        break;
    case cc::AST_NODE_STATEMENT_EXPRESSION:
        lab = codegen_prepass_node_walk(P, x->a);
        break;
    case cc::AST_NODE_COMPOUND_LITERAL:
        lab = codegen_prepass_node_walk(P, x->a);
        break;
    case cc::AST_NODE_INITIALIZER:
        if (x->aux == 1) {
            for (uint32_t i = 0; i < x->c; i++)
                lab |= codegen_prepass_node_walk(P, c->lists[x->b + 3 * i + 2]);
        } else {
            for (uint32_t i = 0; i < x->c; i++)
                lab |= codegen_prepass_node_walk(P, c->lists[x->b + i]);
        }
        break;
    case cc::AST_NODE_BLOCK: {
        int cd = P->cdepth;

        for (uint32_t i = 0; i < x->c; i++)
            lab |= codegen_prepass_node_walk(P, c->lists[x->b + i]);
        P->cdepth = cd;
        break;
    }
    case cc::AST_NODE_EXPRESSION:
    case cc::AST_NODE_RETURN:
    case cc::AST_NODE_GOTO_INDIRECT:
        lab = codegen_prepass_node_walk(P, x->a);
        break;
    case cc::AST_NODE_DECLARATION: {
        const cc::sym *y = &c->syms[x->a];

        lab = codegen_prepass_node_walk(P, x->b);
        if (!x->aux)
            for (cc::ast_qualified_type t = y->ty;
                 codegen_type_is_array(c, t) || codegen_type_is_pointer(c, t);
                 t = T(c, t)->base)
                if ((T(c, t)->flags & cc::AST_TYPE_FLAG_VLA) && T(c, t)->n)
                    lab |= codegen_prepass_node_walk(P, T(c, t)->n);
        if (x->b && y->kind == cc::AST_SYMBOL_VARIABLE)
            codegen_prepass_float_write_note(P, x->a, x->b);
        if (codegen_symbol_is_local_variable(c, x->a)) {
            codegen_prepass_local_note(P, x->a);
            if (x->b && (N(x->b)->op == cc::AST_NODE_INITIALIZER ||
                         N(x->b)->op == cc::AST_NODE_ZERO ||
                         N(x->b)->op == cc::AST_NODE_STRING))
                P->E->local_needs_memory[x->a] =
                    1; /* gen_init_local works on memory */
        }
        if (codegen_symbol_attributes(c, x->a)->catch_count) {
            /* a try block's handlers are entered from the landing pads, after the body */
            uint32_t count;

            P->catches = true;
            codegen_prepass_frame_exposed(P);
            /* (a handler's label is the function's own: the landing pads are made at its end) */
            P->E->symbol_flags[P->fn] |= CODEGEN_SYMBOL_NO_INLINE;
            const uint32_t *h = codegen_catch_scope(c, x->a, &count);

            for (uint32_t i = 0; i < count; i++)
                P->E->label_flags[h[2 * i + 1]] |=
                    CODEGEN_LABEL_REFERENCED | CODEGEN_LABEL_BACKWARD;
        }
        if (codegen_symbol_attributes(c, x->a)->cleanup && c->o->eh)
            /* (the landing pads are made at the end of the function that runs them: a cleanup
               variable of an inlined copy is out of scope there) */
            P->E->symbol_flags[P->fn] |= CODEGEN_SYMBOL_NO_INLINE;
        if (codegen_symbol_attributes(c, x->a)->cleanup ||
            (y->kind == cc::AST_SYMBOL_VARIABLE &&
             (T(c, y->ty)->flags & cc::AST_TYPE_FLAG_VLA)))
            P->cdepth++;
        if (y->kind == cc::AST_SYMBOL_VARIABLE &&
            (T(c, y->ty)->flags & cc::AST_TYPE_FLAG_VLA))
            codegen_prepass_frame_exposed(P);
        /* a __used static local is emitted with its function, referenced or not */
        if (y->kind == cc::AST_SYMBOL_VARIABLE &&
            y->sc == cc::AST_STORAGE_STATIC &&
            codegen_symbol_attributes(c, x->a)->used &&
            !std::atomic_load_explicit(&P->E->claimed[x->a],
                                       std::memory_order_relaxed) &&
            !std::atomic_exchange(&P->E->claimed[x->a], 1))
            codegen_work_enqueue(P->E, x->a);
        break;
    }
    case cc::AST_NODE_IF:
        lab = codegen_prepass_node_walk(P, x->a) |
              codegen_prepass_node_walk(P, x->b) |
              codegen_prepass_node_walk(P, x->c);
        break;
    /* in the order the code is generated: CODEGEN_LABEL_BACKWARD means a jump back */
    case cc::AST_NODE_SWITCH:
        lab = codegen_prepass_node_walk(P, x->a) |
              codegen_prepass_node_walk(P, x->b);
        break;
    case cc::AST_NODE_WHILE:
        P->loopd++;
        lab = codegen_prepass_node_walk(P, x->a) |
              codegen_prepass_node_walk(P, x->b);
        P->loopd--;
        break;
    case cc::AST_NODE_DO:
        P->loopd++;
        lab = codegen_prepass_node_walk(P, x->b);
        lab |= codegen_prepass_node_walk(P, x->a);
        P->loopd--;
        break;
    case cc::AST_NODE_FOR: {
        int cd = P->cdepth;

        /* the init's declarations live in the for statement (gen does not open a block for them) */
        if (x->a && N(x->a)->op == cc::AST_NODE_BLOCK) {
            for (uint32_t i = 0; i < N(x->a)->c; i++)
                lab |= codegen_prepass_node_walk(P, c->lists[N(x->a)->b + i]);
        } else {
            lab |= codegen_prepass_node_walk(P, x->a);
        }
        P->loopd++;
        lab |= codegen_prepass_node_walk(P, x->b);
        lab |= codegen_prepass_node_walk(P, c->lists[x->c + 1]);
        lab |= codegen_prepass_node_walk(P, c->lists[x->c]);
        P->loopd--;
        P->cdepth = cd;
        break;
    }
    case cc::AST_NODE_CASE:
    case cc::AST_NODE_DEFAULT:
        codegen_prepass_node_walk(P, x->c);
        lab = 1;
        break;
    case cc::AST_NODE_LABEL:
        P->E->label_cleanup_depth[x->a] = static_cast<uint16_t>(P->cdepth);
        P->E->label_flags[x->a] |= CODEGEN_LABEL_DEFINED;
        if (c->labels[x->a].addr_taken)
            P->E->label_flags[x->a] |=
                CODEGEN_LABEL_REFERENCED | CODEGEN_LABEL_BACKWARD;
        codegen_prepass_node_walk(P, x->c);
        lab = 1;
        break;
    case cc::AST_NODE_GOTO:
        P->E->label_flags[x->a] |=
            CODEGEN_LABEL_REFERENCED |
            (P->E->label_flags[x->a] & CODEGEN_LABEL_DEFINED
                 ? CODEGEN_LABEL_BACKWARD
                 : 0);
        break;
    case cc::AST_NODE_ASM: {
        const ast_asm_statement *a = &c->asms[x->a];

        for (uint32_t i = 0; i < a->nout + a->nin; i++) {
            if (i < a->nout)
                codegen_prepass_written_mark(P, a->ops[i].expr, true);
            else if (strpbrk(c->strs[a->ops[i].constraint - 1].s, "mQo"))
                codegen_prepass_written_mark(P, a->ops[i].expr, true);
            else if (strpbrk(c->strs[a->ops[i].constraint - 1].s, "gVX<>") &&
                     N(a->ops[i].expr)->op == cc::AST_NODE_VARIABLE &&
                     codegen_symbol_is_local_variable(c, N(a->ops[i].expr)->a))
                P->E->local_needs_memory[N(a->ops[i].expr)->a] =
                    1; /* may become a memory operand */
            lab |= codegen_prepass_node_walk(P, a->ops[i].expr);
        }
        for (auto entry : a->labels_range())
            P->E->label_flags[entry] |=
                CODEGEN_LABEL_REFERENCED |
                (P->E->label_flags[entry] & CODEGEN_LABEL_DEFINED
                     ? CODEGEN_LABEL_BACKWARD
                     : 0);
        break;
    }
    default:
        break;
    }
    if (lab)
        P->E->node_flags[n] |= CODEGEN_NODE_HAS_LABEL;
    return lab;
}

VPRIV int codegen_u32_compare(const void *a, const void *b)
{
    uint32_t x = *static_cast<const uint32_t *>(a),
             y = *static_cast<const uint32_t *>(b);

    if (x < y) {
        return -1;
    } else {
        return static_cast<int>(x > y);
    }
}

/* Inlining preserves a never-written pointer parameter's incoming object
   bound. No AST substitution: emission can run concurrently for other callers.
   Only direct parameters and effect-free actual arguments are covered here. */
VPRIV bool codegen_inline_object_size(codegen_context *e, uint32_t fn,
                                      uint32_t call, uint32_t pointer,
                                      uint32_t mode, i128 *size)
{
    cc::Context *c = e->compile_context;
    if (!fn || !call)
        return false;
    while (N(pointer)->op == cc::AST_NODE_CAST)
        pointer = N(pointer)->a;
    if (N(pointer)->op != cc::AST_NODE_VARIABLE)
        return false;
    uint32_t p = N(pointer)->a;
    if (!codegen_type_is_pointer(c, c->syms[p].ty) ||
        (c->syms[p].flags & cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN) ||
        (e->unit->symbol_flags[p] &
         (CODEGEN_SYMBOL_WRITTEN | CODEGEN_SYMBOL_CONSTANT_WRITTEN)) ||
        (AST_QUALIFIED_TYPE_QUALIFIERS(c->syms[p].ty) &
         cc::AST_QUALIFIER_VOLATILE))
        return false;
    const cc::node *body = N(c->syms[fn].body), *x = N(call);
    cc::Value cv;
    if (!cc::eval(c, mode, &cv) || cv.kind != cc::CC_VALUE_INTEGER ||
        cv.i < 0 || cv.i > 3)
        return false;
    for (uint32_t i = 0; i < body->aux && i < x->c; i++) {
        if (c->lists[body->a + i] != p)
            continue;
        uint32_t arg = c->lists[x->b + i];
        return !codegen_expression_has_side_effects(c, arg) &&
               cc::builtin_object_size(c, arg, static_cast<unsigned>(cv.i),
                                       size);
    }
    return false;
}

/* Is the statement `n` small enough to inline a plain static function with it as its body: no
   inline asm (with `vir`, VIR's builder turns crc32q's template into an operation: that one is
   fine) and no local over-aligned past 16 bytes. */
VPRIV bool codegen_statement_is_tiny(cc::Context *c, uint32_t n, bool vir)
{
    const cc::node *x;

    if (!n)
        return true;
    x = N(n);
    switch (x->op) {
    case cc::AST_NODE_ASM:
        return vir && virbuild_asm_is_crc32q(c, &c->asms[x->a]);
    case cc::AST_NODE_DECLARATION:
        return c->syms[x->a].kind != cc::AST_SYMBOL_VARIABLE ||
               codegen_symbol_alignment(c, x->a) <= 16;
    case cc::AST_NODE_BLOCK:
        for (uint32_t i = 0; i < x->c; i++)
            if (!codegen_statement_is_tiny(c, c->lists[x->b + i], vir))
                return false;
        return true;
    case cc::AST_NODE_IF:
        return codegen_statement_is_tiny(c, x->b, vir) &&
               codegen_statement_is_tiny(c, x->c, vir);
    case cc::AST_NODE_WHILE:
    case cc::AST_NODE_DO:
    case cc::AST_NODE_SWITCH:
        return codegen_statement_is_tiny(c, x->b, vir);
    case cc::AST_NODE_LABEL:
    case cc::AST_NODE_CASE:
    case cc::AST_NODE_DEFAULT:
        return codegen_statement_is_tiny(c, x->c, vir);
    case cc::AST_NODE_FOR:
        return codegen_statement_is_tiny(c, c->lists[x->c + 1], vir);
    default:
        return true;
    }
}
