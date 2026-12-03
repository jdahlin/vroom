/*
 * tail.c: sibling calls (tail calls).  Two ways in: em_tail_candidate, a body that is exactly
 * `return f(args);` forwarding to a direct call, which the direct emitters emit without a frame;
 * and em_tail_sites_find, the calls in tail position of any function whose body takes no address
 * in its frame (the prepass's CODEGEN_NODE_FRAME_EXPOSED; tail-borrow.cpp), which their call lowering jumps to.
 * VIR finds its own on its instructions (codegen/vir/lowering-driver.cpp).
 *
 * em_tail_caller_ok and em_tail_target_ok are the option and attribute rules (-O1 or more, sibling
 * calls not disabled, not instrumented, no interrupt, preserve_most, error or ifunc function, no attribute that
 * disables tail calls or returns twice, and no setjmp-family target), and em_tail_candidate adds the
 * shape: no variadics, the arguments fit the target's register arguments (maxargs), word-sized
 * integer or pointer types.  The target must separately reject ABI and frame states it cannot do;
 * default WebAssembly has no tail call and does not use this.  Called by arm64's and x86-64's tail
 * passes and, for the two rules, by arm64's VIR lowering (arch/a64/vir).
 */
#include "../codegen-internal.h"
#include "common/span.h"

/* the caller's options and attributes allow sibling calls */
VPRIV bool em_tail_caller_ok(codegen_context *e, uint32_t fn)
{
    return e->unit->options->opt && !e->unit->cleanups_disabled &&
           e->unit->options->sibling_calls >= 0 &&
           !e->unit->options->instrument &&
           !codegen_symbol_attributes(e->compile_context, fn)->interrupt &&
           !codegen_symbol_attributes(e->compile_context, fn)->preserve &&
           !(codegen_symbol_attributes(e->compile_context, fn)->flags &
             (CC_ATTRIBUTE_FLAG_TAIL_DISABLE |
              CC_ATTRIBUTE_FLAG_TAIL_RETURNS_TWICE |
              CC_ATTRIBUTE_FLAG_OPTNONE));
}

/* function s may be a sibling call's target (as for its attributes) */
VPRIV bool em_tail_target_ok(codegen_context *e, uint32_t s)
{
    cc::Context *c = e->compile_context;
    const cc::sym *target = &c->syms[s];

    if (target->kind != cc::AST_SYMBOL_FUNCTION ||
        (target->flags & cc::AST_SYMBOL_FLAG_NORETURN) ||
        codegen_symbol_attributes(c, s)->error_fn ||
        codegen_symbol_attributes(c, s)->ifunc ||
        codegen_symbol_attributes(c, s)->interrupt ||
        (codegen_symbol_attributes(c, s)->flags &
         (CC_ATTRIBUTE_FLAG_TAIL_RETURNS_TWICE |
          CC_ATTRIBUTE_FLAG_TAIL_NOT_CALLED)))
        return false;
    return !em_tail_returns_twice(e, s);
}

/* s returns twice: such a function keeps the frame it was called from */
VPRIV bool em_tail_returns_twice(codegen_context *e, uint32_t s)
{
    cc::Context *c = e->compile_context;
    const cc::sym *target = &c->syms[s];

    if (target->kind != cc::AST_SYMBOL_FUNCTION)
        return false;
    /* The standard nonlocal-jump entry points are special even when a caller
	   supplies a plain prototype without the usual returns_twice attribute. */
    return (codegen_symbol_attributes(c, s)->flags &
            CC_ATTRIBUTE_FLAG_TAIL_RETURNS_TWICE) ||
           CODEGEN_IDENTIFIER_IS(target->name, "setjmp") ||
           CODEGEN_IDENTIFIER_IS(target->name, "_setjmp") ||
           CODEGEN_IDENTIFIER_IS(target->name, "sigsetjmp") ||
           CODEGEN_IDENTIFIER_IS(target->name, "__sigsetjmp");
}

/* the call node under casts that keep the register's value, else 0 */
static uint32_t em_tail_call_under(cc::Context *c, uint32_t n)
{
    while (n && N(n)->op == cc::AST_NODE_CAST &&
           (N(n)->aux == cc::AST_CAST_NOP ||
            N(n)->aux == cc::AST_CAST_POINTER_TO_POINTER ||
            N(n)->aux == cc::AST_CAST_VOID))
        n = N(n)->a;
    if (!n || N(n)->op != cc::AST_NODE_CALL ||
        N(n)->aux == cc::AST_CALL_MUSTTAIL)
        return 0;
    return n;
}

/* no argument of call is itself the address of something in this frame, which is gone when a
   sibling call's callee runs: tail-borrow.cpp lets such an address through the prepass because
   the callee drops it, which only a call that keeps the frame can rely on */
static bool em_tail_arguments_outside_frame(cc::Context *c, uint32_t call)
{
    const cc::node *x = N(call);

    for (uint32_t i = 0; i < x->c; i++) {
        const cc::node *a = N(c->lists[x->b + i]);

        while (a->op == cc::AST_NODE_CAST &&
               (a->aux == cc::AST_CAST_NOP ||
                a->aux == cc::AST_CAST_POINTER_TO_POINTER))
            a = N(a->a);
        if ((a->op == cc::AST_NODE_ADDRESS ||
             (a->op == cc::AST_NODE_CAST &&
              (a->aux == cc::AST_CAST_ARRAY_DECAY ||
               a->aux == cc::AST_CAST_VECTOR_ADDRESS))) &&
            !codegen_prepass_lvalue_is_outside_frame(c, a->a))
            return false;
    }
    return true;
}

static void em_tail_site_add(codegen_context *e, uint32_t call)
{
    if (call && em_tail_arguments_outside_frame(e->compile_context, call) &&
        e->tail_site_count < sizeof e->tail_sites / sizeof *e->tail_sites)
        e->tail_sites[e->tail_site_count++] = call;
}

/* the statement n of a function returning rt; last: after it the function returns at once */
static void em_tail_statement(codegen_context *e, uint32_t n,
                              cc::ast_qualified_type rt, bool last)
{
    cc::Context *c = e->compile_context;
    const cc::node *x;
    bool is_void = KIND(c, rt) == cc::AST_TYPE_VOID;

    if (!n)
        return;
    x = N(n);
    switch (x->op) {
    case cc::AST_NODE_BLOCK:
        for (uint32_t i = 0; i < x->c; i++) {
            bool then_returns = last;

            if (i + 1 < x->c) {
                const cc::node *next = N(c->lists[x->b + i + 1]);

                then_returns =
                    is_void && next->op == cc::AST_NODE_RETURN && !next->a;
            }
            em_tail_statement(e, c->lists[x->b + i], rt, then_returns);
        }
        return;
    case cc::AST_NODE_IF:
        em_tail_statement(e, x->b, rt, last);
        em_tail_statement(e, x->c, rt, last);
        return;
    case cc::AST_NODE_WHILE:
    case cc::AST_NODE_DO:
    case cc::AST_NODE_SWITCH:
        em_tail_statement(e, x->b, rt, false);
        return;
    case cc::AST_NODE_FOR:
        em_tail_statement(e, c->lists[x->c + 1], rt, false);
        return;
    case cc::AST_NODE_CASE:
    case cc::AST_NODE_DEFAULT:
    case cc::AST_NODE_LABEL:
        em_tail_statement(e, x->c, rt, last);
        return;
    case cc::AST_NODE_RETURN: {
        uint32_t call = em_tail_call_under(c, x->a);

        if (!call)
            return;
        cc::ast_qualified_type t = N(call)->ty;

        /* the callee leaves the result where this function's caller wants it */
        if (AST_QUALIFIED_TYPE_UNQUALIFIED(t) ==
                AST_QUALIFIED_TYPE_UNQUALIFIED(rt) ||
            (codegen_type_is_pointer(c, t) && codegen_type_is_pointer(c, rt)) ||
            (is_void && KIND(c, t) == cc::AST_TYPE_VOID))
            em_tail_site_add(e, call);
        return;
    }
    case cc::AST_NODE_EXPRESSION: {
        uint32_t call;
        if (last && is_void) {
            call = em_tail_call_under(c, x->a);
        } else {
            call = 0;
        }

        if (!call)
            return;
        cc::ast_qualified_type t = N(call)->ty;

        /* a dropped result: not one left on the x87 stack or in memory */
        if (KIND(c, t) == cc::AST_TYPE_VOID || codegen_type_is_pointer(c, t) ||
            (codegen_type_is_integer(c, t) && codegen_type_size(c, t) <= 8))
            em_tail_site_add(e, call);
        return;
    }
    default:
        return;
    }
}

/* the calls in tail position of function fn, for the direct emitters: `return f(...);`, and in a
   void function a call after which it returns */
VPRIV void em_tail_sites_find(codegen_context *e, uint32_t fn)
{
    cc::Context *c = e->compile_context;

    e->tail_site_count = 0;
    e->sibling = false;
    if (!em_tail_caller_ok(e, fn))
        return;
    codegen_function_walk_ensure(e->unit, c, fn);
    if (e->unit->node_flags[c->syms[fn].body] & CODEGEN_NODE_FRAME_EXPOSED)
        return;
    em_tail_statement(e, c->syms[fn].body, T(c, c->syms[fn].ty)->base, true);
}

VPRIV bool em_tail_site(const codegen_context *e, uint32_t call)
{
    for (auto tail_site : common::vspan(e->tail_sites, e->tail_site_count))
        if (tail_site == call)
            return true;
    return false;
}
