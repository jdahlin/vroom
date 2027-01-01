/*
 * unusedinit.c: do not generate the initializer of an automatic integer that is never referenced.
 *
 * em_unused_init(e, decl, fn, budget) says EM_UNUSED_OMIT (no code at all), EM_UNUSED_EVAL (the
 * initializer has effects: evaluate it, drop the store) or EM_UNUSED_KEEP.  Omission needs a proof:
 * the local is a plain automatic integer with no cleanup, never named, address not taken, and the
 * initializer is pure within the budget (loads through addresses, division, shifts, floating point
 * and builtins are deliberately not accepted).  Brace and string initializers belong to the
 * initializer walker and are kept.  Called by the shared walker, and arm64's statement code.
 */
module;

#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

static bool em_unused_int(cc::Unit *c, cc::AstQualifiedType t)
{
    return codegen_type_is_integer(c, t) && !codegen_type_is_bitint(c, t) &&
           !codegen_type_is_wide(c, t) && codegen_type_size(c, t) - 1 < 8 &&
           !(cc::ast_type_qualifiers(t) & cc::AstQualifierVolatile) &&
           !(ast_type(c, t)->flags & cc::AstTypeFlagAtomic);
}

/* Deliberately excludes loads through addresses, division, shifts, FP and
 * builtins. An exhausted candidate-local budget retains evaluation. */
static bool em_unused_pure(cc::Unit *c, uint32_t n, unsigned *left)
{
    const cc::Node *x = nullptr;

    if (!n || !*left)
        return false;
    --*left;
    x = ast_node(c, n);
    if (!em_unused_int(c, x->ty))
        return false;
    switch (x->op) {
    case cc::AstNodeKind::Number:
        return true;
    case cc::AstNodeKind::Variable:
        return codegen_symbol_is_local_variable(c, x->a) &&
               em_unused_int(c, c->syms[x->a].ty) &&
               c->syms[x->a].sc != cc::AstStorageClass::Static &&
               c->syms[x->a].sc != cc::AstStorageClass::Extern &&
               !codegen_symbol_attributes(c, x->a)->asmname;
    case cc::AstNodeKind::Cast:
        if (x->cast_kind() != cc::AstCastKind::Nop &&
            x->cast_kind() != cc::AstCastKind::Integer &&
            x->cast_kind() != cc::AstCastKind::Bool)
            return false;
        return em_unused_pure(c, x->a, left);
    case cc::AstNodeKind::Unary:
        if (x->aux != lex::LexTokenPlus && x->aux != lex::LexTokenMinus &&
            x->aux != lex::LexTokenTilde && x->aux != lex::LexTokenExclamation)
            return false;
        return em_unused_pure(c, x->a, left);
    case cc::AstNodeKind::Binary:
        switch (x->aux) {
        case lex::LexTokenPlus:
        case lex::LexTokenMinus:
        case lex::LexTokenStar:
        case lex::LexTokenAmpersand:
        case lex::LexTokenPipe:
        case lex::LexTokenCaret:
        case lex::LexTokenLess:
        case lex::LexTokenLessEqual:
        case lex::LexTokenGreater:
        case lex::LexTokenGreaterEqual:
        case lex::LexTokenEqualEqual:
        case lex::LexTokenExclamationEqual:
            break;
        default:
            return false;
        }
        [[fallthrough]];
    case cc::AstNodeKind::LogicalAnd:
    case cc::AstNodeKind::LogicalOr:
    case cc::AstNodeKind::Comma:
        return em_unused_pure(c, x->a, left) && em_unused_pure(c, x->b, left);
    case cc::AstNodeKind::Conditional:
        return em_unused_pure(c, x->a, left) && em_unused_pure(c, x->b, left) &&
               em_unused_pure(c, x->c, left);
    default:
        return false;
    }
}

bool em_unused_local(CodegenContext *e, uint32_t s, uint32_t fn)
{
    cc::Unit *c = e->compile_context;
    const cc::Sym *y = nullptr;
    const cc::Attrs *a = nullptr;

    if (!e->unit->options->opt || e->unit->cleanups_disabled ||
        (e->unit->symbol_flags[s] & CodegenSymbolUsed))
        return false;
    /* fn is supplied by the backend/selector; top also protects an optnone
	 * caller while a different function body is being inlined. */
    if ((fn && (codegen_symbol_attributes(c, fn)->flags &
                cc::CcAttributeFlagOptnone)) ||
        (e->top_symbol && (codegen_symbol_attributes(c, e->top_symbol)->flags &
                           cc::CcAttributeFlagOptnone)))
        return false;
    y = &c->syms[s];
    a = codegen_symbol_attributes(c, s);
    return codegen_symbol_is_local_variable(c, s) &&
           y->kind == cc::AstSymbolKind::Variable &&
           y->sc != cc::AstStorageClass::Static &&
           y->sc != cc::AstStorageClass::Extern &&
           y->sc != cc::AstStorageClass::Typedef &&
           !(y->flags & cc::AstSymbolFlagAddressTaken) &&
           em_unused_int(c, y->ty) &&
           !codegen_type_is_variably_modified(c, y->ty) && !a->cleanup &&
           !a->used && !a->asmname;
}

unsigned em_unused_init(CodegenContext *e, const cc::Node *decl, uint32_t fn,
                        unsigned budget)
{
    cc::Unit *c = e->compile_context;

    if (!em_unused_local(e, decl->a, fn))
        return EmUnusedKeep;
    if (!decl->b)
        return EmUnusedOmit;
    /* Brace/zero initializer records belong to the initializer walker, not
	 * the value emitter. Keep that path rather than treating them as values. */
    if (ast_node(c, decl->b)->op == cc::AstNodeKind::Initializer ||
        ast_node(c, decl->b)->op == cc::AstNodeKind::Zero ||
        ast_node(c, decl->b)->op == cc::AstNodeKind::String)
        return EmUnusedKeep;
    /* Evaluating a value rather than an effects-only expression preserves
	 * internal conversions and traps. The final integer conversion is unused. */
    if (!em_unused_int(c, ast_node(c, decl->b)->ty))
        return EmUnusedKeep;
    if (em_unused_pure(c, decl->b, &budget)) {
        return EmUnusedOmit;
    }
    return EmUnusedEval;
}
} // namespace codegen

} // extern "C++"
