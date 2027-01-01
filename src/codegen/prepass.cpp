/*
 * prepass.c: what the emitter must know about a function before it generates it: which locals are
 * written and how often (register choice, constant propagation), labels, the function's size, whether
 * inlining may take it, and a few per-symbol and per-target answers.
 *
 * codegen_function_walk_ensure (called by references.c, the walker and arm64's call lowering) walks one function's
 * body once, the first time it is emitted or inlined, and publishes the result with a release store
 * (E->walked: 0 not started, 1 being walked, 2 done); a second thread spins until it is 2, so the
 * facts are immutable once visible.  Facts about non-local variables are installed before the
 * workers start and no lazy walk may update them.  The facts must stay conservative: a variable wrongly
 * called unwritten becomes a constant in the generated code.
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
    uint32_t
        indexed; /* the array or pointer operand of the a[b] being walked */
    uint32_t
        borrowed; /* the address-of argument being walked, which its callee does not keep */
};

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

/*
 * The prepass runs per function, the first time a function is emitted or
 * inlined: most of a TU's functions are header inlines nobody uses.  The
 * facts it records (writes to params and locals, labels) belong to that
 * function alone, so one walk per function is all that is needed. Nonlocal
 * variables have conservative immutable facts installed before workers start;
 * no lazy walk may update them.
 */
static int codegen_prepass_node_walk(CodegenPrepassState *state, uint32_t n);

/* -fvcc-fail-walk=NAME, for the tests: the walk of the function NAME fails as
   one that runs out of memory */
void codegen_walk_fail_named(const CodegenUnit *unit, cc::Unit *c, uint32_t s)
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
        if (unit->options->fail_walk) [[unlikely]]
            codegen_walk_fail_named(unit, c, s);
        CodegenPrepassState codegen_prepass_state = {
            .unit = unit,
            .c = c,
            .fn = s,
            .llo = UINT32_MAX,
        };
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
        lab = codegen_prepass_node_walk(state, x->a);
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
        lab = codegen_prepass_node_walk(state, x->a);
    }
        [[fallthrough]];
    case cc::AstNodeKind::Builtin:
        if (x->op == cc::AstNodeKind::Builtin &&
            (x->builtin_id() == cc::BuiltinId::Alloca ||
             x->builtin_id() == cc::BuiltinId::AllocaUninitialized))
            state->unit->function_flags[state->fn] |= CodegenNodeHasAlloca;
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

} // namespace codegen

} // extern "C++"
