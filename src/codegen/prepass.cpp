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
module;

#include <algorithm>
#include <math.h>
#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/literal.h"
#include "port/sync.h"

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

/* Object alignment can exceed the C type alignment. The x86-64 SysV ABI
 * gives arrays of at least 16 bytes 16-byte alignment, clang for WebAssembly too, unless the declaration
 * explicitly requests an alignment (matching Clang's aligned attribute). */
uint32_t codegen_symbol_alignment(cc::Unit *c, uint32_t s)
{
    const cc::Sym *y = &c->syms[s];
    uint32_t a = codegen_type_alignment(c, y->ty);

    common::keep_max(a, y->align);
    if ((target_is_x64(c) || target_is_wasm(c)) && !y->align &&
        codegen_type_is_array(c, y->ty) && codegen_type_size(c, y->ty) >= 16 &&
        a < 16)
        a = 16;
    return a;
}

/* ---------------- prepass: what the emitter needs to know before it starts ---------------- */

/* SVE values live in frame slots and go through Z and P registers only inside
   inline asm (include/arm_sve.h).  What is not lowered: a sizeless argument or
   result (the vector PCS) and operators on sizeless vectors. */
bool codegen_target_supports_sve(cc::Unit *c)
{
    uint32_t loc = 0;
    const char *what = "an SVE argument or result";

    if (!pp::target_is_arm64(c->o->target))
        return true;
    for (uint32_t i = 1; i < codegen_symbol_count(c) && !loc; i++) {
        const cc::Sym *s = &c->syms[i];
        const cc::Ctype *t = ast_type(c, s->ty);

        if (s->kind != cc::AstSymbolKind::Function ||
            !(s->body || s->definition.defined))
            continue;
        if (ast_type_kind(c, t->base) == cc::AstTypeKind::SveBuiltin)
            loc = s->loc;
        for (uint32_t j = 0; j < t->n && !loc; j++)
            if (ast_type_kind(c, c->types.params[t->aux + j]) ==
                cc::AstTypeKind::SveBuiltin)
                loc = s->loc;
    }
    for (uint32_t i = 1; i < c->nnode && !loc; i++) {
        const cc::Node *n = &c->nodes[i];

        if (n->op == cc::AstNodeKind::Call)
            for (uint32_t j = 0; j < n->c && !loc; j++)
                if (ast_type_kind(c, ast_node(c, c->lists[n->b + j])->ty) ==
                    cc::AstTypeKind::SveBuiltin)
                    loc = n->loc;
        if (ast_type_kind(c, n->ty) != cc::AstTypeKind::SveBuiltin)
            continue;
        if (n->op == cc::AstNodeKind::Call || n->op == cc::AstNodeKind::VaArg)
            loc = n->loc;
        else if (n->op == cc::AstNodeKind::Binary ||
                 n->op == cc::AstNodeKind::Unary ||
                 (n->op == cc::AstNodeKind::Cast &&
                  n->cast_kind() != cc::AstCastKind::Nop))
            loc = n->loc, what = "an operator on an SVE value";
    }
    if (!loc)
        return true;
    diag::record_emit(pp::diagnostics(c->p),
                      diag::record_begin(
                          pp::diagnostics(c->p), diag::LevelError, loc,
                          "code generation for %s is not supported yet", what));
    return false;
}

/* Linux x86 and arm64 and macOS arm64 lower bit-precise values. Keep the other targets
   explicit until their runtime precision and calling conventions are checked. */
bool codegen_target_supports_bitint(cc::Unit *c)
{
    if (pp::target_is_x86_64(c->o->target) ||
        pp::target_is_arm64(c->o->target) || target_is_wasm(c))
        return true;
    for (uint32_t i = 1; i < codegen_symbol_count(c); i++) {
        const cc::Sym *s = &c->syms[i];
        const cc::Ctype *t = ast_type(c, s->ty);
        bool bad = false;

        if (s->kind != cc::AstSymbolKind::Function ||
            !(s->body || s->definition.defined))
            continue;
        bad = codegen_type_is_bitint(c, t->base);
        for (uint32_t j = 0; j < t->n && !bad; j++)
            bad = codegen_type_is_bitint(c, c->types.params[t->aux + j]);
        if (bad) {
            diag::record_emit(
                pp::diagnostics(c->p),
                diag::record_begin(
                    pp::diagnostics(c->p), diag::LevelError, s->loc,
                    "_BitInt runtime ABI is not supported on this target yet"));
            return false;
        }
    }
    return true;
}

struct CodegenPrepassState {
    CodegenUnit *unit;
    cc::Unit *c;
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
};

/* the direct calls of the function being walked, until codegen_function_walk_ensure publishes them */
static thread_local common::vector<CodegenCallEdge> codegen_prepass_calls;

/* a local is read or written here: count it for register allocation (8x per loop level) */
static void codegen_prepass_local_note(CodegenPrepassState *state, uint32_t s)
{
    uint32_t w = 1u << (3 * (state->loopd < 4 ? state->loopd : 4)),
             u = state->unit->local_use_weights[s] + w;

    uint16_t selected = 0;
    if (u > 65535) {
        selected = 65535;
    } else {
        selected = static_cast<uint16_t>(u);
    }
    state->unit->local_use_weights[s] = selected;
    state->unit->local_owner[s] = state->fn;
    common::keep_min(state->llo, s);
    common::keep_max(state->lhi, s);
}

/* a[CONST], a a variable */
bool codegen_expression_is_constant_index(cc::Unit *c, uint32_t n)
{
    const cc::Node *x = ast_node(c, n);

    uint32_t b = 0;

    if (x->op != cc::AstNodeKind::Index ||
        ast_node(c, x->a)->op != cc::AstNodeKind::Cast ||
        ast_node(c, x->a)->cast_kind() != cc::AstCastKind::ArrayDecay ||
        ast_node(c, ast_node(c, x->a)->a)->op != cc::AstNodeKind::Variable)
        return false;
    for (b = x->b;
         ast_node(c, b)->op == cc::AstNodeKind::Cast &&
         codegen_type_is_integer(c, ast_node(c, b)->ty) &&
         codegen_type_is_integer(c, ast_node(c, ast_node(c, b)->a)->ty);
         b = ast_node(c, b)->a)
        ;
    return ast_node(c, b)->op == cc::AstNodeKind::Number &&
           c->ipool[ast_node(c, b)->a] >= 0 &&
           c->ipool[ast_node(c, b)->a] < static_cast<I128>(1) << 32;
}

/* the index of a[CONST] (codegen_expression_is_constant_index) */
uint32_t codegen_expression_constant_index(cc::Unit *c, uint32_t n)
{
    uint32_t b = 0;

    for (b = ast_node(c, n)->b; ast_node(c, b)->op == cc::AstNodeKind::Cast;
         b = ast_node(c, b)->a)
        ;
    return static_cast<uint32_t>(c->ipool[ast_node(c, b)->a]);
}

/* va_list is a pointer (Apple), not an array of one record (AAPCS64): it can be a register variable */
static bool codegen_valist_is_scalar(cc::Unit *c)
{
    return ast_type(c, c->t_valist)->kind != cc::AstTypeKind::Array;
}

/* va_list operand n is a scalar: the target's va_list is one, or n is
   Microsoft's (__builtin_ms_va_list, a char * on x86_64-linux-gnu too) */
namespace
{
bool valist_operand_is_scalar(cc::Unit *c, uint32_t n)
{
    return codegen_valist_is_scalar(c) ||
           cc::valist_is_ms(c, ast_node(c, n)->ty);
}
} // namespace

static void codegen_prepass_written_mark(CodegenPrepassState *state, uint32_t n,
                                         bool addr)
{
    cc::Unit *c = state->c;

    for (;;) {
        const cc::Node *x = ast_node(c, n);

        if (x->op == cc::AstNodeKind::Comma) {
            n = x->b; /* match the emitters' comma-lvalue addressing */
        } else if (addr && (x->op == cc::AstNodeKind::PreIncrement ||
                            x->op == cc::AstNodeKind::PreDecrement)) {
            n = x->a; /* &++x (C++: ++x an lvalue): x's address */
        } else if (x->op == cc::AstNodeKind::Member ||
                   (x->op == cc::AstNodeKind::Cast &&
                    (x->cast_kind() == cc::AstCastKind::Nop ||
                     x->cast_kind() == cc::AstCastKind::ArrayDecay))) {
            n = x->a;
        } else if (x->op == cc::AstNodeKind::Index) {
            const cc::Node *b = ast_node(c, x->a);

            if (b->op == cc::AstNodeKind::Cast &&
                b->cast_kind() == cc::AstCastKind::ArrayDecay)
                n = b->a;
            else
                return;
        } else {
            break;
        }
    }
    if (ast_node(c, n)->op == cc::AstNodeKind::Variable &&
        codegen_symbol_is_local_variable(c, ast_node(c, n)->a)) {
        state->unit->symbol_flags[ast_node(c, n)->a] |=
            CodegenSymbolWritten | CodegenSymbolArrayEscapes,
            state->unit->float_facts[ast_node(c, n)->a] |= CodegenFloatFactBad;
        if (addr &&
            codegen_symbol_is_local_variable(state->c, ast_node(c, n)->a))
            state->unit->local_needs_memory[ast_node(c, n)->a] = 1;
    } else if (ast_node(c, n)->op == cc::AstNodeKind::CompoundLiteral &&
               codegen_symbol_is_local_variable(c, ast_node(c, n)->b))
        state->unit->symbol_flags[ast_node(c, n)->b] |= CodegenSymbolWritten;
}

/*
 * `v = CONST` keeps v constant as long as every assignment stores the same
 * value and the initializer agrees (clang -O2 propagates it: the kernel's
 * `bool enable_scs = false; ... if (x) enable_scs = false;` guards references
 * to symbols that do not exist).
 */
/* a floating local's write: fabs(...) is >= 0 or NaN, a constant is what it is */
static void codegen_prepass_float_write_note(CodegenPrepassState *state,
                                             uint32_t s, uint32_t rhs)
{
    cc::Unit *c = state->c;
    uint8_t *f = &state->unit->float_facts[s], k = CodegenFloatFactBad;
    uint32_t ref = 0, callee = 0;
    cc::Value cv{};

    if (!codegen_type_is_float(c, c->syms[s].ty) ||
        !codegen_symbol_is_local_variable(c, s))
        return;
    while (ast_node(c, rhs)->op == cc::AstNodeKind::Cast &&
           codegen_type_is_float(c, ast_node(c, rhs)->ty) &&
           codegen_type_is_float(c, ast_node(c, ast_node(c, rhs)->a)->ty) &&
           codegen_type_size(c, ast_node(c, rhs)->ty) >=
               codegen_type_size(c, ast_node(c, ast_node(c, rhs)->a)->ty))
        rhs = ast_node(c, rhs)->a;
    if (cc::eval(c, rhs, &cv) && (cv.kind == cc::ValueKind::Float ||
                                  cv.kind == cc::ValueKind::Integer)) {
        double v = 0.0;
        if (cv.kind == cc::ValueKind::Float) {
            v = cv.f;
        } else {
            v = static_cast<double>(cv.i);
        }

        if (cv.kind == cc::ValueKind::Float &&
            cv.ld) /* f may be 0 or inf where q is not */
        {
            if (cv.q == 0) {
                k = static_cast<uint8_t>(CodegenFloatFactNonnegative |
                                         CodegenFloatFactZero);
            } else if (!(cv.q >> 127) &&
                       (cv.q << 1) <= (static_cast<U128>(0x7fff) << 113)) {
                k = CodegenFloatFactNonnegative;
            } else {
                k = 0;
            }
        } else {
            if (v == 0 && !signbit(v)) {
                k = static_cast<uint8_t>(CodegenFloatFactNonnegative |
                                         CodegenFloatFactZero);
            } else if (v >= 0) {
                k = CodegenFloatFactNonnegative;
            } else {
                k = 0;
            }
        }
    } else if (ast_node(c, rhs)->op == cc::AstNodeKind::Comma &&
               (ast_node(c, rhs)->aux & cc::AstNodeCommaFpNonnegative)) {
        k = CodegenFloatFactNonnegative;
    } else if (ast_node(c, rhs)->op == cc::AstNodeKind::Call &&
               (callee =
                    codegen_call_direct_callee(c, ast_node(c, rhs)->a, &ref))) {
        const cc::Sym *fn = &c->syms[callee];
        const cc::Ctype *ft = ast_type(c, fn->ty);
        const bool is_double = codegen_identifier_is(fn->name, "fabs");
        const cc::AstTypeKind want =
            is_double ? cc::AstTypeKind::Double : cc::AstTypeKind::Float;
        bool enabled = !state->unit->options->no_builtin;
        /* The per-name option table belongs to the front end; conservatively
		   avoid library facts whenever any named builtin was disabled. */
        for (auto disabled_builtin : state->unit->options->disabled_builtins)
            if (disabled_builtin)
                enabled = false;
        if (enabled &&
            (is_double || codegen_identifier_is(fn->name, "fabsf")) &&
            (fn->flags & cc::AstSymbolFlagGlobal) &&
            fn->sc != cc::AstStorageClass::Static &&
            !codegen_symbol_attributes(c, callee)->asmname &&
            ft->kind == cc::AstTypeKind::Function &&
            ast_type_kind(c, ft->base) == want && ft->n == 1 &&
            ast_type_kind(c, c->types.params[ft->aux]) == want)
            k = CodegenFloatFactNonnegative;
    }
    uint8_t selected = 0;
    if (*f & CodegenFloatFactSeen) {
        selected = static_cast<uint8_t>(
            (*f & ~(CodegenFloatFactNonnegative | CodegenFloatFactZero)) |
            (*f & k & (CodegenFloatFactNonnegative | CodegenFloatFactZero)) |
            (k & CodegenFloatFactBad));
    } else {
        selected = static_cast<uint8_t>(*f | CodegenFloatFactSeen | k);
    }
    *f = selected;
}

static void codegen_prepass_assignment_note(CodegenPrepassState *state,
                                            uint32_t s, uint32_t rhs)
{
    cc::Unit *c = state->c;
    CodegenUnit *unit = state->unit;
    cc::Value cv{};

    if (!codegen_symbol_is_local_variable(c, s) ||
        (unit->symbol_flags[s] & CodegenSymbolWritten))
        return;
    if (!codegen_type_is_integer(c, c->syms[s].ty) || !cc::eval(c, rhs, &cv) ||
        cv.kind != cc::ValueKind::Integer) {
        unit->symbol_flags[s] |= CodegenSymbolWritten;
        return;
    }
    cv.i = codegen_integer_truncate(c, cv.i, c->syms[s].ty);
    if (!(unit->symbol_flags[s] & CodegenSymbolConstantWritten)) {
        unit->symbol_flags[s] |= CodegenSymbolConstantWritten;
        unit->constant_written_values[s] = cv.i;
    } else if (unit->constant_written_values[s] != cv.i) {
        unit->symbol_flags[s] |= CodegenSymbolConstantMultiple;
    }
}

/*
 * Per function, 1 when the TU names it exactly once and that is the callee of a
 * call: a static function clang -O2 inlines whatever its size (its only copy).
 * Every node counts, unevaluated ones and those of functions never emitted too,
 * so a count only errs high (no inlining).
 */
uint8_t *codegen_function_once_flags(cc::Unit *c,
                                     const common::vector<uint8_t> *in_data)
{
    auto *r = static_cast<uint8_t *>(
        calloc(static_cast<size_t>(codegen_symbol_count(c)) + 64,
               1)); /* refs in bits 0-1, calls in 2-3 (saturating) */

    if (!r)
        return nullptr;
    /* (C's functions, saved as VIR: that is what is copied) */
    uint32_t nodes = c->nnode;
    if (in_data) {
        nodes = 0;
        for (uint32_t s = 0; s < codegen_symbol_count(c); s++)
            if ((*in_data)[s])
                r[s] = 3;
    }
    for (uint32_t n = 1; n < nodes; n++) {
        const cc::Node *x = &c->nodes[n];
        uint32_t s = 0;

        if (x->op == cc::AstNodeKind::Variable) {
            s = x->a;
            if (s < codegen_symbol_count(c) &&
                c->syms[s].kind == cc::AstSymbolKind::Function &&
                ((r[s = codegen_symbol_canonical(c, s)] & 3) != 3))
                r[s]++;
        } else if (x->op == cc::AstNodeKind::Call) {
            const cc::Node *f = &c->nodes[x->a];

            while (f->op == cc::AstNodeKind::Cast &&
                   (f->cast_kind() == cc::AstCastKind::FunctionDecay ||
                    f->cast_kind() == cc::AstCastKind::Nop ||
                    f->cast_kind() == cc::AstCastKind::PointerToPointer))
                f = &c->nodes[f->a];
            if (f->op == cc::AstNodeKind::Variable &&
                f->a < codegen_symbol_count(c) &&
                c->syms[f->a].kind == cc::AstSymbolKind::Function &&
                ((r[s = codegen_symbol_canonical(c, f->a)] >> 2) != 3))
                r[s] += 4;
        }
    }
    /* the front end's directly built functions name theirs in VIR: a symbol
       constant is a reference (one per function), a call of it a call */
    if (c->prebuilt_functions) {
        uint32_t count = codegen_symbol_count(c);
        for (uint32_t f = 0; f < c->prebuilt_functions->symbol_span(); f++) {
            const vir::Function *g = c->prebuilt_functions->find(f);
            if (!g)
                continue;
            for (uint32_t i = 0; i < g->insn_count; i++) {
                const vir::Insn &in = g->insns[i];
                if (i < g->constant_count) {
                    if (in.op != vir::Op::Symaddr || in.a >= count)
                        continue;
                    uint32_t s = codegen_symbol_canonical(c, in.a);
                    if ((r[s] & 3) != 3)
                        r[s]++;
                    continue;
                }
                if (!vir::op_is_call(in.op) ||
                    g->insns[in.a].op != vir::Op::Symaddr || g->insns[in.a].b ||
                    g->insns[in.a].c || g->insns[in.a].a >= count)
                    continue;
                uint32_t s = codegen_symbol_canonical(c, g->insns[in.a].a);
                if ((r[s] >> 2) != 3)
                    r[s] += 4;
            }
        }
    }
    for (uint32_t s = 0; s < codegen_symbol_count(c); s++)
        if (c->syms[s].flags & cc::AstSymbolFlagAddressTaken)
            r[codegen_symbol_canonical(c, s)] |= 3; /* (not a call alone) */
    for (auto &entry : common::vspan(r, codegen_symbol_count(c)))
        entry =
            entry == (1 | 4); /* (bit 1: calls setjmp, set by the prepass) */
    return r;
}

/* Shared with the walker: literal control arguments can specialize a copy. */
bool codegen_inline_has_constant_argument(const CodegenUnit *unit, cc::Unit *c,
                                          uint32_t callee, uint32_t call)
{
    if (!call)
        return false;
    const cc::Node *site = ast_node(c, call),
                   *body = ast_node(c, c->syms[callee].body);
    for (uint32_t k = 0; k < site->c && k < body->aux; k++) {
        if (!unit->inline_parameter_reads[c->lists[body->a + k]])
            continue;
        uint32_t a = c->lists[site->b + k];
        cc::Value cv{};
        if (!cc::eval(c, a, &cv))
            continue;
        if (cv.kind == cc::ValueKind::Integer &&
            codegen_type_is_integer(c, ast_node(c, a)->ty))
            return true;
        if (cv.kind == cc::ValueKind::Address && !cv.i && !cv.sym && !cv.str &&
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
bool inline_frame_too_large(CodegenUnit *unit, cc::Unit *c, uint32_t s)
{
    uint64_t bytes = 0;

    codegen_function_walk_ensure(unit, c, s);
    uint32_t lo = unit->function_local_span[2 * s],
             hi = unit->function_local_span[2 * s + 1];
    for (uint32_t l = lo; l <= hi && l < codegen_symbol_count(c); l++) {
        const cc::Sym *y = &c->syms[l];

        if (unit->local_owner[l] != s ||
            y->kind != cc::AstSymbolKind::Variable ||
            y->sc == cc::AstStorageClass::Static ||
            y->sc == cc::AstStorageClass::Extern ||
            y->sc == cc::AstStorageClass::Typedef ||
            codegen_type_is_variably_modified(c, y->ty))
            continue;
        bytes += codegen_type_size(c, y->ty);
        if (bytes > codegen::inline_frame_max)
            return true;
    }
    return false;
}

/* VIR could inline a call to s, its size aside (walk_call_can_inline's other rules, conservatively) */
bool codegen_inline_is_candidate(CodegenUnit *unit, cc::Unit *c, uint32_t s)
{
    const cc::Sym *y = &c->syms[s];
    const cc::Ctype *ft = nullptr;

    if (y->kind != cc::AstSymbolKind::Function ||
        !(y->flags & cc::AstSymbolFlagDefined) ||
        !(y->body || y->definition.defined))
        return false;
    /* (fmin and its like mean the library's function: math-calls computes the call) */
    if (codegen_math_function(unit, c, s))
        return false;
    ft = ast_type(c, y->ty);
    /* (an unprototyped one too: walk_call_can_inline checks each call's
       arguments) */
    if ((ft->flags & cc::AstTypeFlagVariadic) ||
        SymbolInfo::of(c, s, false).parameter_count(c) > 64 ||
        (unit->symbol_flags[s] & CodegenSymbolNoInline) || (unit->once[s] & 2))
        return false;
    if (y->flags & cc::AstSymbolFlagAlwaysInline)
        return true;
    if (codegen::inline_frame_too_large(unit, c, s))
        return false;
    /* an external function too, as clang: this unit's definition is the one
     * called unless it is weak */
    return !(y->flags & cc::AstSymbolFlagWeak) &&
           !codegen_is_noinline(unit, y->flags);
}

/*
 * VIR's inlining sizes, bottom-up as LLVM's inliner: inline_sizes[s] is s's AST nodes
 * plus the size of each callee it inlines (one whose size is at most
 * walk_inline_vir_max, or always_inline), so a copy of s costs inline_sizes[s] however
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
static bool codegen_inline_search_walks(cc::Unit *c, uint32_t s)
{
    return c->syms[s].kind == cc::AstSymbolKind::Function && c->syms[s].body &&
           (c->syms[s].flags & cc::AstSymbolFlagDefined) &&
           codegen_symbol_canonical(c, s) == s;
}

void codegen_inline_sizes_init(CodegenUnit *unit, cc::Unit *c, void *edge_space)
{
    size_t n = static_cast<size_t>(codegen_symbol_count(c)) + 64;

    unit->inline_parameter_reads = static_cast<uint8_t *>(calloc(n, 1));
    unit->call_edge_offsets = static_cast<uint32_t *>(calloc(n, 4));
    unit->call_edge_counts = static_cast<uint32_t *>(calloc(n, 4));
    unit->recursion_groups = static_cast<uint32_t *>(calloc(n, 4));
    unit->inline_sizes = static_cast<uint16_t *>(calloc(n, 2));
    unit->inline_sized = static_cast<std::atomic<uint8_t> *>(calloc(n, 1));
    if (!unit->inline_parameter_reads || !unit->call_edge_offsets ||
        !unit->call_edge_counts || !unit->recursion_groups ||
        !unit->inline_sizes || !unit->inline_sized)
        common::out_of_memory();
    unit->call_edges = static_cast<CodegenCallEdge *>(edge_space);
    unit->call_edge_count = 0;
    port::mutex_init(&unit->call_edge_mutex);
    port::mutex_init(&unit->inline_size_mutex);
}

void codegen_inline_sizes_free(CodegenUnit *unit)
{
    if (!unit->inline_sizes)
        return;
    free(unit->inline_parameter_reads), free(unit->call_edge_offsets),
        free(unit->call_edge_counts), free(unit->recursion_groups);
    free(unit->inline_sizes), free(static_cast<void *>(unit->inline_sized));
    free(unit->inline_search.index), free(unit->inline_search.low),
        free(unit->inline_search.stack), free(unit->inline_search.calls);
    free(unit->inline_search.next), free(unit->inline_search.on_stack);
    port::mutex_destroy(&unit->call_edge_mutex);
    port::mutex_destroy(&unit->inline_size_mutex);
    unit->inline_parameter_reads = nullptr;
    unit->call_edge_offsets = unit->call_edge_counts = unit->recursion_groups =
        nullptr;
    unit->inline_sizes = nullptr;
    unit->inline_sized = nullptr;
    memset(&unit->inline_search, 0, sizeof unit->inline_search);
}

/* a function the search reaches: walked (its calls recorded), numbered, on the stacks */
static void codegen_inline_search_visit(CodegenUnit *unit, cc::Unit *c,
                                        uint32_t w, uint32_t *csp, uint32_t *sp)
{
    CodegenInlineSearchState *state = &unit->inline_search;

    if (codegen_inline_search_walks(c, w))
        codegen_function_walk_ensure(unit, c, w);
    state->calls[*csp] = w, state->next[(*csp)++] = 0;
    state->index[w] = state->low[w] = ++state->count, state->stack[(*sp)++] = w,
    state->on_stack[w] = 1;
}

/* the nodes a copy of t adds to its caller.  Of an always_inline function that is one return (an
   intrinsic: header code for an instruction or two), the call, its designator, the block and the
   return are gone, and each parameter's read is the argument, which the caller's size has */
static uint32_t codegen_copy_size(const CodegenUnit *unit, const cc::Unit *c,
                                  uint32_t t)
{
    const uint32_t size = unit->inline_sizes[t];
    const auto *y = &c->syms[t];
    if (!(y->flags & cc::AstSymbolFlagAlwaysInline) || !y->body)
        return size;
    const cc::Node *body = ast_node(c, y->body);
    if (body->op != cc::AstNodeKind::Block || body->c != 1 ||
        ast_node(c, c->lists[body->b])->op != cc::AstNodeKind::Return)
        return size;
    const uint32_t gone = 5 + 2 * body->aux;
    return std::max(size, gone + 1) - gone;
}

/* Tarjan, iterative, from r; a group is finished callees first, so its sizes are computed there */
static void codegen_inline_search(CodegenUnit *unit, cc::Unit *c, uint32_t r)
{
    CodegenInlineSearchState *state = &unit->inline_search;
    uint32_t sp = 0, csp = 0;
    uint32_t lim{walk_inline_vir_max};

    if (!state->index) {
        size_t n = static_cast<size_t>(codegen_symbol_count(c)) + 64;

        state->index = static_cast<uint32_t *>(calloc(n, 4)),
        state->low = static_cast<uint32_t *>(calloc(n, 4)),
        state->stack = static_cast<uint32_t *>(malloc(n * 4));
        state->calls = static_cast<uint32_t *>(malloc(n * 4)),
        state->next = static_cast<uint32_t *>(malloc(n * 4)),
        state->on_stack = static_cast<uint8_t *>(calloc(n, 1));
        if (!state->index || !state->low || !state->stack || !state->calls ||
            !state->next || !state->on_stack)
            common::out_of_memory();
    }
    if (state->index[r])
        return;
    codegen_inline_search_visit(unit, c, r, &csp, &sp);
    while (csp) {
        uint32_t v = state->calls[csp - 1];

        if (state->next[csp - 1] < unit->call_edge_counts[v]) {
            uint32_t w = unit->call_edges[unit->call_edge_offsets[v] +
                                          state->next[csp - 1]++]
                             .callee;

            if (!state->index[w])
                codegen_inline_search_visit(unit, c, w, &csp, &sp);
            else if (state->on_stack[w] && state->index[w] < state->low[v])
                state->low[v] = state->index[w];
            continue;
        }
        csp--;
        if (csp && state->low[v] < state->low[state->calls[csp - 1]])
            state->low[state->calls[csp - 1]] = state->low[v];
        if (state->low[v] != state->index[v])
            continue;
        /* v roots a group: pop it, then sizes (the group's callees outside it are done) */
        uint32_t top = sp;

        do
            unit->recursion_groups[state->stack[--sp]] = v,
            state->on_stack[state->stack[sp]] = 0;
        while (state->stack[sp] != v);
        for (uint32_t k = sp; k < top; k++) {
            uint32_t s = state->stack[k],
                     z = codegen_inline_search_walks(c, s)
                             ? unit->function_node_counts[s]
                             : 0;

            for (uint32_t j = 0; j < unit->call_edge_counts[s]; j++) {
                CodegenCallEdge edge =
                    unit->call_edges[unit->call_edge_offsets[s] + j];
                uint32_t t = edge.callee;

                if (unit->recursion_groups[t] == v ||
                    !codegen_inline_is_candidate(unit, c, t))
                    continue;
                bool take = c->syms[t].flags & cc::AstSymbolFlagAlwaysInline;
                if (!take) {
                    bool once =
                        (unit->once[t] & 1) &&
                        c->syms[t].sc == cc::AstStorageClass::Static &&
                        !codegen_symbol_attributes(c, t)->used &&
                        unit->function_node_counts[s] <= walk_inline_once_max;
                    if (once) {
                        take = unit->function_node_counts[t] <=
                               walk_inline_once_max;
                    } else {
                        take = unit->inline_sizes[t] <= lim ||
                               (unit->inline_sizes[t] <=
                                    lim * walk_inline_constant_factor &&
                                codegen_inline_has_constant_argument(
                                    unit, c, t, edge.call));
                    }
                }
                if (take) {
                    z = std::min(z + codegen_copy_size(unit, c, t), 65535u);
                    unit->function_flags[s] |=
                        unit->function_flags[t] & CodegenNodeNeedsSource;
                }
            }
            if (z > 65535) {
                unit->inline_sizes[s] = 65535;
            } else {
                unit->inline_sizes[s] = static_cast<uint16_t>(z);
            }
        }
        for (uint32_t k = sp; k < top; k++)
            std::atomic_store_explicit(&unit->inline_sized[state->stack[k]], 1,
                                       std::memory_order_release);
    }
}

static void codegen_inline_sizes_ensure(CodegenUnit *unit, cc::Unit *c,
                                        uint32_t s)
{
    if (std::atomic_load_explicit(&unit->inline_sized[s],
                                  std::memory_order_acquire)) [[likely]]
        return;
    VLOCK(unit->inline_size_mutex);
    if (unit->inline_search.running) /* a search that failed left it so */
        common::job_leave();
    unit->inline_search.running = true;
    codegen_inline_search(unit, c, s);
    unit->inline_search.running = false;
}

uint32_t codegen_inline_size(CodegenUnit *unit, cc::Unit *c, uint32_t s)
{
    codegen_inline_sizes_ensure(unit, c, s);
    return unit->inline_sizes[s];
}

bool codegen_function_stays(CodegenUnit *unit, cc::Unit *c, uint32_t s)
{
    if (c->syms[s].flags & cc::AstSymbolFlagAlwaysInline)
        return false;
    return codegen_math_function(unit, c, s) ||
           (unit->symbol_flags[s] & CodegenSymbolNoInline) ||
           (unit->function_flags[s] & CodegenNodeLabelAddress) ||
           (codegen_body_flags(c, s) & cc::AstBodyFlagFenvAccess) ||
           codegen::inline_frame_too_large(unit, c, s);
}

bool codegen_inline_needs_source(CodegenUnit *unit, cc::Unit *c, uint32_t s)
{
    codegen_inline_sizes_ensure(unit, c, s);
    return unit->function_flags[s] & CodegenNodeNeedsSource;
}

uint32_t codegen_recursion_group(CodegenUnit *unit, cc::Unit *c, uint32_t s)
{
    codegen_inline_sizes_ensure(unit, c, s);
    return unit->recursion_groups[s];
}

/*
 * The prepass runs per function, the first time a function is emitted or
 * inlined: most of a TU's functions are header inlines nobody uses.  The
 * facts it records (writes to params and locals, labels) belong to that
 * function alone, so one walk per function is all that is needed. Nonlocal
 * variables have conservative immutable facts installed before workers start;
 * no lazy walk may update them.
 */
/* VIR's inlining sizes: a direct call to callee, made at node site */
static void codegen_prepass_call_edge(CodegenPrepassState *state,
                                      uint32_t callee, uint32_t site)
{
    cc::Unit *c = state->c;

    if (!state->record_calls)
        return;
    codegen_prepass_calls.push_back(VCC_LITERAL(
        CodegenCallEdge, codegen_symbol_canonical(c, callee), site));
}

static int codegen_prepass_node_walk(CodegenPrepassState *state, uint32_t n);

/* -fvcc-fail-walk=NAME, for the tests: the walk of the function NAME fails as
   one that runs out of memory */
static void codegen_walk_fail_named(const CodegenUnit *unit, cc::Unit *c,
                                    uint32_t s)
{
    const port::Vident *id =
        &port::intern_ents[SymbolInfo::of(c, s, false).name_id];
    const char *name = unit->options->fail_walk;

    if (strlen(name) == id->len && !memcmp(name, id->s, id->len))
        common::out_of_memory();
}

void codegen_function_walk_ensure(CodegenUnit *unit, cc::Unit *c, uint32_t s)
{
    uint8_t st =
        std::atomic_load_explicit(&unit->walked[s], std::memory_order_acquire);

    if (st == 2) [[likely]]
        return;
    st = 0;
    if (std::atomic_compare_exchange_strong(&unit->walked[s], &st, 1)) {
        codegen_prepass_calls.clear();
        if (unit->options->fail_walk) [[unlikely]]
            codegen_walk_fail_named(unit, c, s);
        CodegenPrepassState codegen_prepass_state = {
            .unit = unit,
            .c = c,
            .fn = s,
            .llo = UINT32_MAX,
            .record_calls =
                unit->inline_sizes && codegen_inline_search_walks(c, s)};
        double t = 0.0;
        if (unit->stats) {
            t = port::clock_seconds();
        } else {
            t = 0;
        }
        SymbolInfo y = SymbolInfo::of(c, s, false);

        for (uint32_t i = 0; i < y.parameter_count(c);
             i++) { /* params, used or not */
            codegen_prepass_local_note(&codegen_prepass_state,
                                       y.parameter(c, i));
            /* a parameter's incoming value is a write of any value: the
               writes seen say nothing of it */
            unit->float_facts[y.parameter(c, i)] |= CodegenFloatFactBad;
        }
        codegen_prepass_node_walk(&codegen_prepass_state, y.body);
        if (codegen_prepass_state
                .catches) /* (the allocators know no edge from a call to a landing pad) */
            for (uint32_t l = codegen_prepass_state.llo;
                 l <= codegen_prepass_state.lhi && l < codegen_symbol_count(c);
                 l++)
                if (unit->local_owner[l] == s)
                    unit->local_needs_memory[l] = 1;
        unit->function_local_span[2 * s] = codegen_prepass_state.llo,
                                      unit->function_local_span[2 * s + 1] =
                                          codegen_prepass_state.lhi;
        if (codegen_prepass_state.nodes > 65535) {
            unit->function_node_counts[s] = 65535;
        } else {
            unit->function_node_counts[s] =
                static_cast<uint16_t>(codegen_prepass_state.nodes);
        }
        if (!codegen_prepass_calls
                 .empty()) { /* (a search reads them once walked[s] is 2) */
            uint32_t k = 0;

            {
                VLOCK(unit->call_edge_mutex);
                k = unit->call_edge_count;
                unit->call_edge_count += codegen_prepass_calls.size();
            }
            memcpy(unit->call_edges + k, codegen_prepass_calls.data(),
                   static_cast<size_t>(codegen_prepass_calls.size()) *
                       sizeof *unit->call_edges);
            unit->call_edge_offsets[s] = k,
            unit->call_edge_counts[s] = codegen_prepass_calls.size();
        }
        if (unit->stats)
            unit->walk_nanoseconds +=
                static_cast<uint64_t>((port::clock_seconds() - t) * 1e9),
                unit->walk_total++;
        std::atomic_store_explicit(&unit->walked[s], 2,
                                   std::memory_order_release);
        return;
    }
    while (std::atomic_load_explicit(&unit->walked[s],
                                     std::memory_order_acquire) != 2)
        /* another thread is walking it: a few microseconds, or it failed */
        if (std::atomic_load_explicit(&unit->failed, std::memory_order_relaxed))
            common::job_leave();
}

/* a static initializer takes a label's address (&&l, &&l - &&m, { &&l }) */
static bool codegen_initializer_has_label_address(cc::Unit *c, uint32_t n)
{
    const cc::Node *x = nullptr;

    if (!n)
        return false;
    x = ast_node(c, n);
    switch (x->op) {
    case cc::AstNodeKind::LabelAddress:
        return true;
    case cc::AstNodeKind::Initializer:
        for (uint32_t i = 0; i < x->c;
             i++) /* the layout codegen_expression_has_side_effects() reads */
        {
            uint32_t selected = 0;
            if (x->aux == 1) {
                selected = c->lists[x->b + 3 * i + 2];
            } else {
                selected = c->lists[x->b + i];
            }
            if (codegen_initializer_has_label_address(c, selected))
                return true;
        }
        return false;
    case cc::AstNodeKind::Cast:
    case cc::AstNodeKind::Address:
    case cc::AstNodeKind::Unary:
        return codegen_initializer_has_label_address(c, x->a);
    case cc::AstNodeKind::Binary:
        return codegen_initializer_has_label_address(c, x->a) ||
               codegen_initializer_has_label_address(c, x->b);
    default:
        return false;
    }
}

/* walks every node; returns whether it contains a label (or case) */
/* the object the lvalue (or array) n designates is not in this function's frame: static
   storage, or reached through a pointer, whose making is noted where it happens */
bool codegen_prepass_lvalue_is_outside_frame(cc::Unit *c, uint32_t n)
{
    for (;;) {
        const cc::Node *x = ast_node(c, n);

        switch (x->op) {
        case cc::AstNodeKind::Variable:
            return !codegen_symbol_is_local_variable(c, x->a) ||
                   c->syms[x->a].sc == cc::AstStorageClass::Static ||
                   c->syms[x->a].sc == cc::AstStorageClass::Extern;
        case cc::AstNodeKind::String:
        case cc::AstNodeKind::Dereference:
            return true;
        case cc::AstNodeKind::Member:
            n = x->a;
            break;
        case cc::AstNodeKind::Comma:
            n = x->b;
            break;
        case cc::AstNodeKind::Index:
            if (ast_node(c, x->a)->op != cc::AstNodeKind::Cast ||
                ast_node(c, x->a)->cast_kind() != cc::AstCastKind::ArrayDecay)
                return true;
            n = ast_node(c, x->a)->a;
            break;
        default: /* a compound literal, a call's result, ... */
            return false;
        }
    }
}

static void codegen_prepass_frame_exposed(CodegenPrepassState *state)
{
    state->unit->function_flags[state->fn] |= CodegenNodeFrameExposed;
}

static void codegen_prepass_address_note(CodegenPrepassState *state, uint32_t n)
{
    if (!codegen_prepass_lvalue_is_outside_frame(state->c, n))
        codegen_prepass_frame_exposed(state);
}

static int codegen_prepass_node_walk(CodegenPrepassState *state, uint32_t n)
{
    cc::Unit *c = state->c;
    const cc::Node *x = nullptr;
    int lab = 0;

    if (!n)
        return false;
    x = ast_node(c, n);
    state->nodes++;
    if (x->op == cc::AstNodeKind::CallInto)
        codegen_prepass_address_note(state, x->a);
    if (x->op == cc::AstNodeKind::Asm)
        codegen_prepass_frame_exposed(state);
    switch (x->op) {
    case cc::AstNodeKind::Variable:
        if (state->unit->inline_parameter_reads && !state->discard_param &&
            (c->syms[x->a].flags & cc::AstSymbolFlagParameter))
            state->unit->inline_parameter_reads[x->a] = 1;
        /* locals belong to this walk alone (globals' flags are shared between threads) */
        if (codegen_symbol_is_local_variable(c, x->a)) {
            state->unit->symbol_flags[x->a] |= CodegenSymbolUsed;
            codegen_prepass_local_note(state, x->a);
        } else {
            const cc::Sym *y = &c->syms[x->a];

            /* a static local holding a label address: the function has one copy */
            if (y->kind == cc::AstSymbolKind::Variable &&
                y->sc == cc::AstStorageClass::Static &&
                !(y->flags & cc::AstSymbolFlagGlobal) && y->body &&
                codegen_initializer_has_label_address(c, y->body))
                state->unit->symbol_flags[state->fn] |= CodegenSymbolNoInline;
        }
        return false;
    case cc::AstNodeKind::Number:
    case cc::AstNodeKind::BitintNumber:
    case cc::AstNodeKind::FloatNumber:
    case cc::AstNodeKind::String:
    case cc::AstNodeKind::Zero:
        return false;
    case cc::AstNodeKind::SizeofVla:
        lab = codegen_prepass_node_walk(state, x->a);
        for (cc::AstQualifiedType t = x->b; codegen_type_is_array(c, t);
             t = ast_type(c, t)->base)
            if ((ast_type(c, t)->flags & cc::AstTypeFlagVla) &&
                ast_type(c, t)->n)
                lab |= codegen_prepass_node_walk(state, ast_type(c, t)->n);
        break;
    case cc::AstNodeKind::LabelAddress:
        state->unit->label_flags[x->a] |=
            CodegenLabelReferenced | CodegenLabelBackward;
        state->unit->function_flags[state->fn] |= CodegenNodeLabelAddress;
        return false;
    case cc::AstNodeKind::
        VaArg: /* va_arg reads and advances a scalar va_list through its address */
        if (valist_operand_is_scalar(c, x->a))
            codegen_prepass_written_mark(state, x->a, true);
        lab = codegen_prepass_node_walk(state, x->a);
        break;
    case cc::AstNodeKind::Member:
    case cc::AstNodeKind::Dereference:
    case cc::AstNodeKind::Unary:
        lab = codegen_prepass_node_walk(state, x->a);
        break;
    case cc::AstNodeKind::Cast: {
        if (x->cast_kind() == cc::AstCastKind::ArrayDecay ||
            (x->cast_kind() == cc::AstCastKind::BitCast &&
             (ast_node(c, x->a)->flags & cc::AstNodeFlagLvalue)))
            codegen_prepass_written_mark(state, x->a, true);
        /* (an array or vector only indexed here hands its address to no one) */
        if ((x->cast_kind() == cc::AstCastKind::ArrayDecay ||
             x->cast_kind() == cc::AstCastKind::VectorAddress) &&
            n != state->indexed && n != state->borrowed)
            codegen_prepass_address_note(state, x->a);
        bool saved = state->discard_param;
        if (ast_type_kind(c, x->ty) == cc::AstTypeKind::Void) {
            uint32_t a = x->a;
            while (ast_node(c, a)->op == cc::AstNodeKind::Cast)
                a = ast_node(c, a)->a;
            if (ast_node(c, a)->op == cc::AstNodeKind::Variable &&
                (c->syms[ast_node(c, a)->a].flags & cc::AstSymbolFlagParameter))
                state->discard_param = true;
        }
        lab = codegen_prepass_node_walk(state, x->a);
        state->discard_param = saved;
        break;
    }
    case cc::AstNodeKind::Address:
        codegen_prepass_written_mark(state, x->a, true);
        if (n != state->borrowed)
            codegen_prepass_address_note(state, x->a);
        lab = codegen_prepass_node_walk(state, x->a);
        break;
    case cc::AstNodeKind::PreIncrement:
    case cc::AstNodeKind::PreDecrement:
    case cc::AstNodeKind::PostIncrement:
    case cc::AstNodeKind::PostDecrement:
        codegen_prepass_written_mark(state, x->a, false);
        lab = codegen_prepass_node_walk(state, x->a);
        break;
    case cc::AstNodeKind::Assign:
        if (!x->aux && ast_node(c, x->a)->op == cc::AstNodeKind::Variable)
            codegen_prepass_assignment_note(state, ast_node(c, x->a)->a, x->b),
                codegen_prepass_float_write_note(state, ast_node(c, x->a)->a,
                                                 x->b);
        else if (!x->aux && codegen_expression_is_constant_index(c, x->a)) {
            uint32_t s = ast_node(c, ast_node(c, ast_node(c, x->a)->a)->a)->a;

            if (codegen_symbol_is_local_variable(c, s))
                state->unit->symbol_flags[s] |= CodegenSymbolWritten;
        } else
            codegen_prepass_written_mark(state, x->a, false);
        lab = codegen_prepass_node_walk(state, x->a) |
              codegen_prepass_node_walk(state, x->b);
        break;
    case cc::AstNodeKind::Index:
        if (codegen_expression_is_constant_index(c, n)) {
            /* a[CONST]: the array does not escape here */
            lab = codegen_prepass_node_walk(state, ast_node(c, x->a)->a) |
                  codegen_prepass_node_walk(state, x->b);
            break;
        }
        state->indexed = x->a;
        [[fallthrough]];
    case cc::AstNodeKind::CallInto:
    case cc::AstNodeKind::Binary:
    case cc::AstNodeKind::LogicalAnd:
    case cc::AstNodeKind::LogicalOr:
    case cc::AstNodeKind::Comma:
    case cc::AstNodeKind::Complex:
        lab = codegen_prepass_node_walk(state, x->a) |
              codegen_prepass_node_walk(state, x->b);
        break;
    case cc::AstNodeKind::Conditional:
        lab = codegen_prepass_node_walk(state, x->a) |
              codegen_prepass_node_walk(state, x->b) |
              codegen_prepass_node_walk(state, x->c);
        break;
    case cc::AstNodeKind::Call: {
        uint32_t ref = 0, callee = codegen_call_direct_callee(c, x->a, &ref);

        /* a musttail call is a jump out of its own function only */
        if (x->aux == cc::AstCallMusttail)
            state->unit->symbol_flags[state->fn] |= CodegenSymbolNoInline;

        if (callee && ((codegen_symbol_attributes(c, callee)->flags &
                        CcAttributeFlagTailReturnsTwice) ||
                       codegen_name_returns_twice(c->syms[callee].name))) {
            codegen_prepass_frame_exposed(state);
            state->unit->function_flags[state->fn] |= CodegenNodeCallsSetjmp;
            /* VIR: a function calling setjmp is not inlined (as LLVM): the caller's promoted
               locals would take their values at the setjmp after a longjmp */
            if (state->unit->once)
                state->unit->once[state->fn] |= 2;
        }
        if (callee && codegen_symbol_attributes(c, callee)->error_fn)
            state->unit->symbol_flags[state->fn] |= CodegenSymbolMustFold,
                state->unit->function_flags[state->fn] |=
                CodegenNodeNeedsSource;
        if (callee)
            codegen_prepass_call_edge(state, callee, n);
        lab = codegen_prepass_node_walk(state, x->a);
    }
        [[fallthrough]];
    case cc::AstNodeKind::Builtin:
        if (x->op == cc::AstNodeKind::Builtin &&
            (x->builtin_id() == cc::BuiltinId::Alloca ||
             x->builtin_id() == cc::BuiltinId::AllocaUninitialized))
            state->unit->function_flags[state->fn] |= CodegenNodeHasAlloca;
        if (x->op == cc::AstNodeKind::Builtin &&
            (x->builtin_id() == cc::BuiltinId::ConstantP ||
             x->builtin_id() == cc::BuiltinId::ObjectSize ||
             x->builtin_id() == cc::BuiltinId::DynamicObjectSize))
            state->unit->function_flags[state->fn] |= CodegenNodeNeedsSource;
        if (x->op == cc::AstNodeKind::Builtin &&
            x->builtin_id() == cc::BuiltinId::Setjmp)
            state->unit->function_flags[state->fn] |=
                CodegenNodeCallsSetjmp | CodegenNodeBuiltinSetjmp;
        if (x->op == cc::AstNodeKind::Builtin &&
            (x->builtin_id() == cc::BuiltinId::Alloca ||
             x->builtin_id() == cc::BuiltinId::AllocaUninitialized ||
             x->builtin_id() == cc::BuiltinId::Setjmp ||
             x->builtin_id() == cc::BuiltinId::FrameAddress ||
             x->builtin_id() == cc::BuiltinId::VaStart))
            codegen_prepass_frame_exposed(state);
        for (uint32_t i = 0; i < x->c; i++) {
            uint32_t a = c->lists[x->b + i], ref = 0;

            if (x->op == cc::AstNodeKind::Call) {
                uint32_t to = codegen_call_direct_callee(c, x->a, &ref);

                if (to)
                    state->borrowed = em_argument_borrowed(
                        c, state->unit->borrow_serial, to, i, a);
            }
            lab |= codegen_prepass_node_walk(state, a);
        }
        /*
		 * The va builtins take their va_lists' addresses (Apple's char *
		 * could otherwise be a register variable): every operand.
		 */
        if (x->op == cc::AstNodeKind::Builtin &&
            (x->builtin_id() == cc::BuiltinId::VaStart ||
             x->builtin_id() == cc::BuiltinId::VaCopy ||
             x->builtin_id() == cc::BuiltinId::VaEnd))
            for (uint32_t i = 0;
                 i < x->c &&
                 i < (x->builtin_id() == cc::BuiltinId::VaCopy ? 2u : 1u);
                 i++)
                if ((i == 0 && x->builtin_id() != cc::BuiltinId::VaEnd) ||
                    valist_operand_is_scalar(c, c->lists[x->b + i]))
                    codegen_prepass_written_mark(state, c->lists[x->b + i],
                                                 true);
        break;
    case cc::AstNodeKind::StatementExpression:
        lab = codegen_prepass_node_walk(state, x->a);
        break;
    case cc::AstNodeKind::CompoundLiteral:
        lab = codegen_prepass_node_walk(state, x->a);
        break;
    case cc::AstNodeKind::Initializer:
        if (x->aux == 1) {
            for (uint32_t i = 0; i < x->c; i++)
                lab |= codegen_prepass_node_walk(state,
                                                 c->lists[x->b + 3 * i + 2]);
        } else {
            for (uint32_t i = 0; i < x->c; i++)
                lab |= codegen_prepass_node_walk(state, c->lists[x->b + i]);
        }
        break;
    case cc::AstNodeKind::Block: {
        int cd = state->cdepth;

        for (uint32_t i = 0; i < x->c; i++)
            lab |= codegen_prepass_node_walk(state, c->lists[x->b + i]);
        state->cdepth = cd;
        break;
    }
    case cc::AstNodeKind::Expression:
    case cc::AstNodeKind::Return:
    case cc::AstNodeKind::GotoIndirect:
        lab = codegen_prepass_node_walk(state, x->a);
        break;
    case cc::AstNodeKind::Declaration: {
        const cc::Sym *y = &c->syms[x->a];

        lab = codegen_prepass_node_walk(state, x->b);
        if (!x->aux)
            for (cc::AstQualifiedType t = y->ty;
                 codegen_type_is_array(c, t) || codegen_type_is_pointer(c, t);
                 t = ast_type(c, t)->base)
                if ((ast_type(c, t)->flags & cc::AstTypeFlagVla) &&
                    ast_type(c, t)->n)
                    lab |= codegen_prepass_node_walk(state, ast_type(c, t)->n);
        if (x->b && y->kind == cc::AstSymbolKind::Variable)
            codegen_prepass_float_write_note(state, x->a, x->b);
        if (codegen_symbol_is_local_variable(c, x->a)) {
            codegen_prepass_local_note(state, x->a);
            if (x->b &&
                (ast_node(c, x->b)->op == cc::AstNodeKind::Initializer ||
                 ast_node(c, x->b)->op == cc::AstNodeKind::Zero ||
                 ast_node(c, x->b)->op == cc::AstNodeKind::String))
                state->unit->local_needs_memory[x->a] =
                    1; /* gen_init_local works on memory */
        }
        if (codegen_symbol_attributes(c, x->a)->catch_count) {
            /* a try block's handlers are entered from the landing pads, after the body */
            uint32_t count = 0;

            state->catches = true;
            codegen_prepass_frame_exposed(state);
            /* (a handler's label is the function's own: the landing pads are made at its end) */
            state->unit->symbol_flags[state->fn] |= CodegenSymbolNoInline;
            const uint32_t *h = codegen_catch_scope(c, x->a, &count);

            for (uint32_t i = 0; i < count; i++)
                state->unit->label_flags[h[2 * i + 1]] |=
                    CodegenLabelReferenced | CodegenLabelBackward;
        }
        if (codegen_symbol_attributes(c, x->a)->cleanup)
            state->unit->function_flags[state->fn] |= CodegenNodeHasCleanup;
        if (codegen_symbol_attributes(c, x->a)->cleanup && c->o->eh)
            /* (the landing pads are made at the end of the function that runs them: a cleanup
               variable of an inlined copy is out of scope there) */
            state->unit->symbol_flags[state->fn] |= CodegenSymbolNoInline;
        if (codegen_symbol_attributes(c, x->a)->cleanup ||
            (y->kind == cc::AstSymbolKind::Variable &&
             (ast_type(c, y->ty)->flags & cc::AstTypeFlagVla)))
            state->cdepth++;
        if (y->kind == cc::AstSymbolKind::Variable &&
            (ast_type(c, y->ty)->flags & cc::AstTypeFlagVla))
            codegen_prepass_frame_exposed(state);
        /* a __used static local is emitted with its function, referenced or not */
        if (y->kind == cc::AstSymbolKind::Variable &&
            y->sc == cc::AstStorageClass::Static &&
            codegen_symbol_attributes(c, x->a)->used &&
            !std::atomic_load_explicit(&state->unit->claimed[x->a],
                                       std::memory_order_relaxed) &&
            !std::atomic_exchange(&state->unit->claimed[x->a], 1))
            codegen_work_enqueue(state->unit, x->a);
        break;
    }
    case cc::AstNodeKind::If:
        lab = codegen_prepass_node_walk(state, x->a) |
              codegen_prepass_node_walk(state, x->b) |
              codegen_prepass_node_walk(state, x->c);
        break;
    /* in the order the code is generated: CODEGEN_LABEL_BACKWARD means a jump back */
    case cc::AstNodeKind::Switch:
        lab = codegen_prepass_node_walk(state, x->a) |
              codegen_prepass_node_walk(state, x->b);
        break;
    case cc::AstNodeKind::While:
        state->loopd++;
        lab = codegen_prepass_node_walk(state, x->a) |
              codegen_prepass_node_walk(state, x->b);
        state->loopd--;
        break;
    case cc::AstNodeKind::Do:
        state->loopd++;
        lab = codegen_prepass_node_walk(state, x->b);
        lab |= codegen_prepass_node_walk(state, x->a);
        state->loopd--;
        break;
    case cc::AstNodeKind::For: {
        int cd = state->cdepth;

        /* the init's declarations live in the for statement (gen does not open a block for them) */
        if (x->a && ast_node(c, x->a)->op == cc::AstNodeKind::Block) {
            for (uint32_t i = 0; i < ast_node(c, x->a)->c; i++)
                lab |= codegen_prepass_node_walk(
                    state, c->lists[ast_node(c, x->a)->b + i]);
        } else {
            lab |= codegen_prepass_node_walk(state, x->a);
        }
        state->loopd++;
        lab |= codegen_prepass_node_walk(state, x->b);
        lab |= codegen_prepass_node_walk(state, c->lists[x->c + 1]);
        lab |= codegen_prepass_node_walk(state, c->lists[x->c]);
        state->loopd--;
        state->cdepth = cd;
        break;
    }
    case cc::AstNodeKind::Case:
    case cc::AstNodeKind::Default:
        codegen_prepass_node_walk(state, x->c);
        lab = 1;
        break;
    case cc::AstNodeKind::Label:
        state->unit->label_cleanup_depth[x->a] =
            static_cast<uint16_t>(state->cdepth);
        state->unit->label_flags[x->a] |= CodegenLabelDefined;
        if (c->labels[x->a].addr_taken)
            state->unit->label_flags[x->a] |=
                CodegenLabelReferenced | CodegenLabelBackward;
        codegen_prepass_node_walk(state, x->c);
        lab = 1;
        break;
    case cc::AstNodeKind::Goto:
        state->unit->label_flags[x->a] |=
            CodegenLabelReferenced |
            (state->unit->label_flags[x->a] & CodegenLabelDefined
                 ? CodegenLabelBackward
                 : 0);
        break;
    case cc::AstNodeKind::Asm: {
        const AstAsmStatement *a = &c->asms[x->a];

        for (uint32_t i = 0; i < a->nout + a->nin; i++) {
            if (i < a->nout)
                codegen_prepass_written_mark(state, a->ops[i].expr, true);
            else if (strpbrk(c->strs[a->ops[i].constraint - 1].s, "mQo"))
                codegen_prepass_written_mark(state, a->ops[i].expr, true);
            else if (strpbrk(c->strs[a->ops[i].constraint - 1].s, "gVX<>") &&
                     ast_node(c, a->ops[i].expr)->op ==
                         cc::AstNodeKind::Variable &&
                     codegen_symbol_is_local_variable(
                         c, ast_node(c, a->ops[i].expr)->a))
                state->unit
                    ->local_needs_memory[ast_node(c, a->ops[i].expr)->a] =
                    1; /* may become a memory operand */
            /* (an immediate, or what may be one) */
            cc::Value immediate{};
            if (i >= a->nout &&
                strpbrk(c->strs[a->ops[i].constraint - 1].s,
                        "insIJKLMNOPSZe") &&
                !cc::eval(c, a->ops[i].expr, &immediate))
                state->unit->function_flags[state->fn] |=
                    CodegenNodeNeedsSource;
            lab |= codegen_prepass_node_walk(state, a->ops[i].expr);
        }
        for (auto entry : a->labels_range())
            state->unit->label_flags[entry] |=
                CodegenLabelReferenced |
                (state->unit->label_flags[entry] & CodegenLabelDefined
                     ? CodegenLabelBackward
                     : 0);
        break;
    }
    default:
        break;
    }
    if (lab)
        state->unit->node_flags[n] |= CodegenNodeHasLabel;
    return lab;
}

/* Inlining preserves a never-written pointer parameter's incoming object
   bound. No AST substitution: emission can run concurrently for other callers.
   Only direct parameters and effect-free actual arguments are covered here. */
bool codegen_inline_object_size(CodegenContext *e, uint32_t fn, uint32_t call,
                                uint32_t pointer, uint32_t mode, I128 *size)
{
    cc::Unit *c = e->compile_context;
    if (!fn || !call)
        return false;
    while (ast_node(c, pointer)->op == cc::AstNodeKind::Cast)
        pointer = ast_node(c, pointer)->a;
    if (ast_node(c, pointer)->op != cc::AstNodeKind::Variable)
        return false;
    uint32_t p = ast_node(c, pointer)->a;
    if (!codegen_type_is_pointer(c, c->syms[p].ty) ||
        (c->syms[p].flags & cc::AstSymbolFlagAddressTaken) ||
        (e->unit->symbol_flags[p] &
         (CodegenSymbolWritten | CodegenSymbolConstantWritten)) ||
        (cc::ast_type_qualifiers(c->syms[p].ty) & cc::AstQualifierVolatile))
        return false;
    const cc::Node *body = ast_node(c, c->syms[fn].body),
                   *x = ast_node(c, call);
    cc::Value cv{};
    if (!cc::eval(c, mode, &cv) || cv.kind != cc::ValueKind::Integer ||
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
bool codegen_statement_is_tiny(cc::Unit *c, uint32_t n, bool vir)
{
    const cc::Node *x = nullptr;

    if (!n)
        return true;
    x = ast_node(c, n);
    switch (x->op) {
    case cc::AstNodeKind::Asm:
        return vir && virbuild_asm_is_crc32q(c, &c->asms[x->a]);
    case cc::AstNodeKind::Declaration:
        return c->syms[x->a].kind != cc::AstSymbolKind::Variable ||
               codegen_symbol_alignment(c, x->a) <= 16;
    case cc::AstNodeKind::Block:
        for (uint32_t i = 0; i < x->c; i++)
            if (!codegen_statement_is_tiny(c, c->lists[x->b + i], vir))
                return false;
        return true;
    case cc::AstNodeKind::If:
        return codegen_statement_is_tiny(c, x->b, vir) &&
               codegen_statement_is_tiny(c, x->c, vir);
    case cc::AstNodeKind::While:
    case cc::AstNodeKind::Do:
    case cc::AstNodeKind::Switch:
        return codegen_statement_is_tiny(c, x->b, vir);
    case cc::AstNodeKind::Label:
    case cc::AstNodeKind::Case:
    case cc::AstNodeKind::Default:
        return codegen_statement_is_tiny(c, x->c, vir);
    case cc::AstNodeKind::For:
        return codegen_statement_is_tiny(c, c->lists[x->c + 1], vir);
    default:
        return true;
    }
}
} // namespace codegen

} // extern "C++"
