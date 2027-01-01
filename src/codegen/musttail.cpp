/*
 * musttail (AST_CALL_MUSTTAIL): the call a return statement returns is a jump at every level, in the
 * direct emitters and VIR.  The front end has checked clang's rules (matching signatures, nothing
 * to destroy); here and in the targets' call lowering, a case with no guarantee is an error, never
 * an ordinary call.  A function with such a call is not inlined (prepass.cpp).
 */
module;

#include <stdint.h>
#include "common/attributes.h"

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

VNORETURN void codegen_musttail_refuse(CodegenContext *e, const char *why)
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
static void codegen_musttail_preserved_check(CodegenContext *e, uint32_t call,
                                             uint32_t function, uint32_t callee)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, call);
    SymbolInfo own_info = SymbolInfo::of(c, function, false);
    const cc::Attrs *own = codegen_symbol_attributes(c, function);
    const cc::Attrs *theirs = nullptr;

    if (ast_node(c, callee)->op == cc::AstNodeKind::Variable)
        theirs = codegen_symbol_attributes(c, ast_node(c, callee)->a);
    if (!theirs || theirs->preserve != own->preserve)
        codegen_musttail_refuse(
            e, "preserve_most: a callee with another calling convention");
    if (!target_is_x64(c))
        return;
    for (uint32_t i = 0; i < x->c; i++) {
        uint32_t argument = c->lists[x->b + i];

        /* through the lvalue conversion, and the &*this C++'s lowering
           passes for the object argument */
        for (;;) {
            if (ast_node(c, argument)->op == cc::AstNodeKind::Cast)
                argument = ast_node(c, argument)->a;
            else if (ast_node(c, argument)->op == cc::AstNodeKind::Address &&
                     ast_node(c, ast_node(c, argument)->a)->op ==
                         cc::AstNodeKind::Dereference)
                argument = ast_node(c, ast_node(c, argument)->a)->a;
            else
                break;
        }
        uint32_t p = 0;
        if (i < own_info.parameter_count(c))
            p = own_info.parameter(c, i);
        if (!p || ast_node(c, argument)->op != cc::AstNodeKind::Variable ||
            ast_node(c, argument)->a != p ||
            (c->syms[p].flags & cc::AstSymbolFlagAddressTaken) ||
            (e->unit->symbol_flags[p] &
             (CodegenSymbolWritten | CodegenSymbolConstantWritten)) ||
            (cc::ast_type_qualifiers(c->syms[p].ty) & cc::AstQualifierVolatile))
            codegen_musttail_refuse(
                e, "preserve_most: an argument that is not the caller's own "
                   "parameter passed on unchanged");
    }
}

/* the call node call in function (the caller's symbol) */
void codegen_musttail_check(CodegenContext *e, uint32_t call, uint32_t function)
{
    cc::Unit *c = e->compile_context;
    uint32_t callee = ast_node(c, call)->a;

    e->current_location = ast_node(c, call)->loc; /* (the errors' place) */
    if (e->unit->options->instrument &&
        !(codegen_symbol_attributes(c, function) &&
          codegen_symbol_attributes(c, function)->noinstr))
        codegen_musttail_refuse(e, "-finstrument-functions");
    while (ast_node(c, callee)->op == cc::AstNodeKind::Cast)
        callee = ast_node(c, callee)->a;
    if (ast_node(c, callee)->op == cc::AstNodeKind::Variable &&
        c->syms[ast_node(c, callee)->a].kind == cc::AstSymbolKind::Builtin)
        codegen_musttail_refuse(e, "a builtin function");
    if (codegen_symbol_attributes(c, function)->preserve !=
        cc::AstPreserve::Nothing)
        codegen_musttail_preserved_check(e, call, function, callee);
}
} // namespace codegen

} // extern "C++"
