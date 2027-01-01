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
module;

#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

/* the caller's options and attributes allow sibling calls */
bool em_tail_caller_ok(CodegenContext *e, uint32_t fn)
{
    return e->unit->options->opt && !e->unit->cleanups_disabled &&
           e->unit->options->sibling_calls >= 0 &&
           !e->unit->options->instrument &&
           !codegen_symbol_attributes(e->compile_context, fn)->interrupt &&
           codegen_symbol_attributes(e->compile_context, fn)->preserve ==
               cc::AstPreserve::Nothing &&
           !(codegen_symbol_attributes(e->compile_context, fn)->flags &
             (cc::CcAttributeFlagTailDisable |
              cc::CcAttributeFlagTailReturnsTwice |
              cc::CcAttributeFlagOptnone));
}

/* function s may be a sibling call's target (as for its attributes) */
bool em_tail_target_ok(CodegenContext *e, uint32_t s)
{
    cc::Unit *c = e->compile_context;
    const cc::Sym *target = &c->syms[s];

    if (target->kind != cc::AstSymbolKind::Function ||
        (target->flags & cc::AstSymbolFlagNoreturn) ||
        codegen_symbol_attributes(c, s)->error_fn ||
        codegen_symbol_attributes(c, s)->ifunc ||
        codegen_symbol_attributes(c, s)->interrupt ||
        (codegen_symbol_attributes(c, s)->flags &
         (cc::CcAttributeFlagTailReturnsTwice |
          cc::CcAttributeFlagTailNotCalled)))
        return false;
    return !em_tail_returns_twice(e, s);
}

/* s returns twice: such a function keeps the frame it was called from */
bool em_tail_returns_twice(CodegenContext *e, uint32_t s)
{
    cc::Unit *c = e->compile_context;
    const cc::Sym *target = &c->syms[s];

    if (target->kind != cc::AstSymbolKind::Function)
        return false;
    return (codegen_symbol_attributes(c, s)->flags &
            cc::CcAttributeFlagTailReturnsTwice) ||
           codegen_name_returns_twice(target->name);
}

/* the call node under casts that keep the register's value, else 0 */
static uint32_t em_tail_call_under(cc::Unit *c, uint32_t n)
{
    while (n && ast_node(c, n)->op == cc::AstNodeKind::Cast &&
           (ast_node(c, n)->cast_kind() == cc::AstCastKind::Nop ||
            ast_node(c, n)->cast_kind() == cc::AstCastKind::PointerToPointer ||
            ast_node(c, n)->cast_kind() == cc::AstCastKind::Void))
        n = ast_node(c, n)->a;
    if (!n || ast_node(c, n)->op != cc::AstNodeKind::Call ||
        ast_node(c, n)->aux == cc::AstCallMusttail)
        return 0;
    return n;
}

/* no argument of call is itself the address of something in this frame, which is gone when a
   sibling call's callee runs: tail-borrow.cpp lets such an address through the prepass because
   the callee drops it, which only a call that keeps the frame can rely on */
static bool em_tail_arguments_outside_frame(cc::Unit *c, uint32_t call)
{
    const cc::Node *x = ast_node(c, call);

    for (uint32_t i = 0; i < x->c; i++) {
        const cc::Node *a = ast_node(c, c->lists[x->b + i]);

        while (a->op == cc::AstNodeKind::Cast &&
               (a->cast_kind() == cc::AstCastKind::Nop ||
                a->cast_kind() == cc::AstCastKind::PointerToPointer))
            a = ast_node(c, a->a);
        if ((a->op == cc::AstNodeKind::Address ||
             (a->op == cc::AstNodeKind::Cast &&
              (a->cast_kind() == cc::AstCastKind::ArrayDecay ||
               a->cast_kind() == cc::AstCastKind::VectorAddress))) &&
            !codegen_prepass_lvalue_is_outside_frame(c, a->a))
            return false;
    }
    return true;
}

static void em_tail_site_add(CodegenContext *e, uint32_t call)
{
    if (call && em_tail_arguments_outside_frame(e->compile_context, call) &&
        e->tail_site_count < sizeof e->tail_sites / sizeof *e->tail_sites)
        e->tail_sites[e->tail_site_count++] = call;
}

/* the statement n of a function returning rt; last: after it the function returns at once */
static void em_tail_statement(CodegenContext *e, uint32_t n,
                              cc::AstQualifiedType rt, bool last)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = nullptr;
    bool is_void = ast_type_kind(c, rt) == cc::AstTypeKind::Void;

    if (!n)
        return;
    x = ast_node(c, n);
    switch (x->op) {
    case cc::AstNodeKind::Block:
        for (uint32_t i = 0; i < x->c; i++) {
            bool then_returns = last;

            if (i + 1 < x->c) {
                const cc::Node *next = ast_node(c, c->lists[x->b + i + 1]);

                then_returns =
                    is_void && next->op == cc::AstNodeKind::Return && !next->a;
            }
            em_tail_statement(e, c->lists[x->b + i], rt, then_returns);
        }
        return;
    case cc::AstNodeKind::If:
        em_tail_statement(e, x->b, rt, last);
        em_tail_statement(e, x->c, rt, last);
        return;
    case cc::AstNodeKind::While:
    case cc::AstNodeKind::Do:
    case cc::AstNodeKind::Switch:
        em_tail_statement(e, x->b, rt, false);
        return;
    case cc::AstNodeKind::For:
        em_tail_statement(e, c->lists[x->c + 1], rt, false);
        return;
    case cc::AstNodeKind::Case:
    case cc::AstNodeKind::Default:
    case cc::AstNodeKind::Label:
        em_tail_statement(e, x->c, rt, last);
        return;
    case cc::AstNodeKind::Return: {
        uint32_t call = em_tail_call_under(c, x->a);

        if (!call)
            return;
        cc::AstQualifiedType t = ast_node(c, call)->ty;

        /* the callee leaves the result where this function's caller wants it */
        if (cc::ast_type_unqualified(t) == cc::ast_type_unqualified(rt) ||
            (codegen_type_is_pointer(c, t) && codegen_type_is_pointer(c, rt)) ||
            (is_void && ast_type_kind(c, t) == cc::AstTypeKind::Void))
            em_tail_site_add(e, call);
        return;
    }
    case cc::AstNodeKind::Expression: {
        uint32_t call = 0;
        if (last && is_void) {
            call = em_tail_call_under(c, x->a);
        } else {
            call = 0;
        }

        if (!call)
            return;
        cc::AstQualifiedType t = ast_node(c, call)->ty;

        /* a dropped result: not one left on the x87 stack or in memory */
        if (ast_type_kind(c, t) == cc::AstTypeKind::Void ||
            codegen_type_is_pointer(c, t) ||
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
void em_tail_sites_find(CodegenContext *e, uint32_t fn)
{
    cc::Unit *c = e->compile_context;

    e->tail_site_count = 0;
    e->sibling = false;
    if (!em_tail_caller_ok(e, fn))
        return;
    codegen_function_walk_ensure(e->unit, c, fn);
    if (e->unit->function_flags[fn] & CodegenNodeFrameExposed)
        return;
    em_tail_statement(e, c->syms[fn].body, ast_type(c, c->syms[fn].ty)->base,
                      true);
}

bool em_tail_site(const CodegenContext *e, uint32_t call)
{
    for (auto tail_site : common::vspan(e->tail_sites, e->tail_site_count))
        if (tail_site == call)
            return true;
    return false;
}
} // namespace codegen

} // extern "C++"
