/*
 * expression-queries.c: small questions about the shape of an expression that more than one
 * backend asks.
 *
 * codegen_call_direct_callee finds the callee symbol of a call through casts, and returns 0 for builtins (setting
 * *ref to their name reference) and for calls through a cast to a different function type, which
 * must stay indirect.  Both functions are used by the walker, arm64's call lowering and the
 * prepass; they read the AST only.
 */
#include "codegen-internal.h"
namespace codegen
{

VPRIV bool codegen_type_is_pointer_to_vla(cc::Context *c,
                                          cc::AstQualifiedType ptr)
{
    const cc::Ctype *b = T(c, T(c, ptr)->base);

    return b->kind == cc::AstTypeArray && (b->flags & cc::AstTypeFlagVla);
}

/* the callee sym of a direct call, or 0 */
VPRIV uint32_t codegen_call_direct_callee(cc::Context *c, uint32_t fn,
                                          uint32_t *ref)
{
    const cc::Node *f = N(fn);

    while (
        f->op == cc::AstNodeCast &&
        (f->aux == cc::AstCastFunctionDecay || f->aux == cc::AstCastNop ||
         f->aux == cc::AstCastPointerToPointer) &&
        (N(f->a)->op == cc::AstNodeVariable || N(f->a)->op == cc::AstNodeCast))
        f = N(f->a);
    if (f->op != cc::AstNodeVariable)
        return 0;
    if (c->syms[f->a].kind == cc::AstSymbolBuiltin) {
        *ref = CODEGEN_REFERENCE_MAKE(CodegenReferenceName,
                                      (uint32_t)c->syms[f->a].val);
        return 0;
    }
    if (c->syms[f->a].kind != cc::AstSymbolFunction)
        return 0;
    /* calls through a cast to another function type stay direct only if the types agree */
    if (N(fn)->op == cc::AstNodeCast && N(N(fn)->a)->op == cc::AstNodeCast)
        return 0;
    *ref = CODEGEN_REFERENCE_MAKE(CodegenReferenceSymbol,
                                  codegen_symbol_canonical(c, f->a));
    return codegen_symbol_canonical(c, f->a);
}
} // namespace codegen
