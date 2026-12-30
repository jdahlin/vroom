/*
 * expression-queries.c: small questions about the shape of an expression that more than one
 * backend asks.
 *
 * codegen_call_direct_callee finds the callee symbol of a call through casts, and returns 0 for builtins (setting
 * *ref to their name reference) and for calls through a cast to a different function type, which
 * must stay indirect.  Both functions are used by the walker, arm64's call lowering and the
 * prepass; they read the AST only.
 */
module;

#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

bool codegen_type_is_pointer_to_vla(cc::Unit *c, cc::AstQualifiedType ptr)
{
    const cc::Ctype *b = ast_type(c, ast_type(c, ptr)->base);

    return b->kind == cc::AstTypeKind::Array && (b->flags & cc::AstTypeFlagVla);
}

/* the callee sym of a direct call, or 0 */
uint32_t codegen_call_direct_callee(cc::Unit *c, uint32_t fn, uint32_t *ref)
{
    const cc::Node *f = ast_node(c, fn);

    while (f->op == cc::AstNodeKind::Cast &&
           (f->cast_kind() == cc::AstCastKind::FunctionDecay ||
            f->cast_kind() == cc::AstCastKind::Nop ||
            f->cast_kind() == cc::AstCastKind::PointerToPointer) &&
           (ast_node(c, f->a)->op == cc::AstNodeKind::Variable ||
            ast_node(c, f->a)->op == cc::AstNodeKind::Cast))
        f = ast_node(c, f->a);
    if (f->op != cc::AstNodeKind::Variable)
        return 0;
    if (c->syms[f->a].kind == cc::AstSymbolKind::Builtin) {
        *ref = reference_make(CodegenReferenceName,
                              static_cast<uint32_t>(c->syms[f->a].val));
        return 0;
    }
    if (c->syms[f->a].kind != cc::AstSymbolKind::Function)
        return 0;
    /* calls through a cast to another function type stay direct only if the types agree */
    if (ast_node(c, fn)->op == cc::AstNodeKind::Cast &&
        ast_node(c, ast_node(c, fn)->a)->op == cc::AstNodeKind::Cast)
        return 0;
    *ref = reference_make(CodegenReferenceSymbol,
                          codegen_symbol_canonical(c, f->a));
    return codegen_symbol_canonical(c, f->a);
}
} // namespace codegen

} // extern "C++"
