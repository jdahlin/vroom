/*
 * musttail (AST_CALL_MUSTTAIL): the call a return statement returns is a jump at every level, in the
 * direct emitters and VIR.  The front end has checked clang's rules (matching signatures, nothing
 * to destroy); here and in the targets' call lowering, a case with no guarantee is an error, never
 * an ordinary call.  A function with such a call is not inlined (prepass.cpp).
 */
#include "codegen-internal.h"

VPRIV __attribute__((noreturn)) void codegen_musttail_refuse(codegen_context *e,
                                                             const char *why)
{
    codegen_fatal_report(
        e, e->current_location,
        "cannot guarantee the tail call 'musttail' requires: %s", why);
}

/*
 * [ext:gnu_attributes] The callee of a preserve_most or preserve_all caller
 * has the same convention.  On x86-64 the caller also gives its own caller back the registers it entered with, and restores them before the jump.
 * Argument registers are among them (not on AArch64), so there a tail call can
 * only pass on what the caller received: every argument is the caller's
 * parameter at that place, never written.  Any other argument would be
 * overwritten by the restore (clang 23 does that) or would leave the caller's
 * caller with a changed register.
 */
static void codegen_musttail_preserved_check(codegen_context *e, uint32_t call,
                                             uint32_t function, uint32_t callee)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(call), *body = N(c->syms[function].body);
    const attrs *own = codegen_symbol_attributes(c, function);
    const attrs *theirs = nullptr;

    if (N(callee)->op == cc::AST_NODE_VARIABLE)
        theirs = codegen_symbol_attributes(c, N(callee)->a);
    if (!theirs || theirs->preserve != own->preserve)
        codegen_musttail_refuse(
            e, "preserve_most: a callee with another calling convention");
    if (!CODEGEN_IS_X64(c))
        return;
    for (uint32_t i = 0; i < x->c; i++) {
        uint32_t argument = c->lists[x->b + i];

        /* through the lvalue conversion, and the &*this C++'s lowering
           passes for the object argument */
        for (;;) {
            if (N(argument)->op == cc::AST_NODE_CAST)
                argument = N(argument)->a;
            else if (N(argument)->op == cc::AST_NODE_ADDRESS &&
                     N(N(argument)->a)->op == cc::AST_NODE_DEREFERENCE)
                argument = N(N(argument)->a)->a;
            else
                break;
        }
        uint32_t p = 0;
        if (i < body->aux)
            p = c->lists[body->a + i];
        if (!p || N(argument)->op != cc::AST_NODE_VARIABLE ||
            N(argument)->a != p ||
            (c->syms[p].flags & cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN) ||
            (e->unit->symbol_flags[p] &
             (CODEGEN_SYMBOL_WRITTEN | CODEGEN_SYMBOL_CONSTANT_WRITTEN)) ||
            (AST_QUALIFIED_TYPE_QUALIFIERS(c->syms[p].ty) &
             cc::AST_QUALIFIER_VOLATILE))
            codegen_musttail_refuse(
                e, "preserve_most: an argument that is not the caller's own "
                   "parameter passed on unchanged");
    }
}

/* the call node call in function (the caller's symbol) */
VPRIV void codegen_musttail_check(codegen_context *e, uint32_t call,
                                  uint32_t function)
{
    cc::Context *c = e->compile_context;
    uint32_t callee = N(call)->a;

    e->current_location = N(call)->loc; /* (the errors' place) */
    if (WASM(c))
        codegen_musttail_refuse(e, "WebAssembly");
    if (CODEGEN_IS_WIN64(c))
        codegen_musttail_refuse(e, "Windows x64");
    if (e->unit->options->instrument &&
        !(codegen_symbol_attributes(c, function) &&
          codegen_symbol_attributes(c, function)->noinstr))
        codegen_musttail_refuse(e, "-finstrument-functions");
    while (N(callee)->op == cc::AST_NODE_CAST)
        callee = N(callee)->a;
    if (N(callee)->op == cc::AST_NODE_VARIABLE &&
        c->syms[N(callee)->a].kind == cc::AST_SYMBOL_BUILTIN)
        codegen_musttail_refuse(e, "a builtin function");
    if (codegen_symbol_attributes(c, function)->preserve)
        codegen_musttail_preserved_check(e, call, function, callee);
}
