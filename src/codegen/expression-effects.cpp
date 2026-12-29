/*
 * expression-effects.c: codegen_expression_casts_strip and codegen_expression_has_side_effects: what evaluating an expression does.
 *
 * codegen_expression_has_side_effects follows clang's Expr::HasSideEffects, with "possible" effects counted: calls, writes,
 * increments, inline asm, volatile and atomic accesses, and the builtins that store or trap.  The
 * answer errs towards true (loops, gotos, unknown nodes: yes), so callers use it only to prove that
 * dropping or reordering an expression is safe, never to find dead code from a `false`.  Used by the
 * shared walker, the prepass and the arm64 and x86-64 emitters.
 */
module;

#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

uint32_t codegen_expression_casts_strip(cc::Unit *c, uint32_t n)
{
    while (ast_node(c, n)->op == cc::AstNodeCast)
        n = ast_node(c, n)->a;
    return n;
}

/* clang's Expr::HasSideEffects (with possible effects): calls, writes, volatile reads */
bool codegen_expression_has_side_effects(cc::Unit *c, uint32_t n)
{
    const cc::Node *x = nullptr;

    if (!n)
        return false;
    x = ast_node(c, n);
    if (((cc::ast_type_qualifiers(x->ty) & cc::AstQualifierVolatile) ||
         (ast_type(c, x->ty)->flags & cc::AstTypeFlagAtomic)) &&
        (x->op == cc::AstNodeVariable || x->op == cc::AstNodeDereference ||
         x->op == cc::AstNodeMember || x->op == cc::AstNodeIndex))
        return true;
    switch (x->op) {
    case cc::AstNodeNumber:
    case cc::AstNodeFloatNumber:
    case cc::AstNodeString:
    case cc::AstNodeVariable:
    case cc::AstNodeZero:
    case cc::AstNodeLabelAddress:
        return false;
    case cc::AstNodeCall:
    case cc::AstNodeAssign:
    case cc::AstNodePreIncrement:
    case cc::AstNodePreDecrement:
    case cc::AstNodePostIncrement:
    case cc::AstNodePostDecrement:
    case cc::AstNodeAsm:
        return true;
    case cc::AstNodeBuiltin:
        switch (x->aux) {
        case cc::CcBuiltinVaStart:
        case cc::CcBuiltinVaCopy:
        case cc::CcBuiltinVaEnd:
        case cc::CcBuiltinAlloca:
        case cc::CcBuiltinTrap:
        case cc::CcBuiltinDebugtrap:
        case cc::CcBuiltinClearCache:
        case cc::CcBuiltinUnreachable:
        case cc::CcBuiltinAddOverflow:
        case cc::CcBuiltinSubOverflow:
        case cc::CcBuiltinMulOverflow: /* store the result */
        case cc::CcBuiltinAddc:
        case cc::CcBuiltinSubc:
            return true;
        default:
            if (x->aux >= cc::CcBuiltinAtomicLoadN &&
                x->aux <= cc::CcBuiltinAtomicSignalFence)
                return true;
            if (x->aux == cc::CcBuiltinConstantP)
                return false; /* its operand is not evaluated */
            if (x->aux >= cc::CcBuiltinArmNop && x->aux <= cc::CcBuiltinArmTrap)
                return true;
            for (uint32_t i = 0; i < x->c; i++)
                if (codegen_expression_has_side_effects(c, c->lists[x->b + i]))
                    return true;
            return false;
        }
    case cc::AstNodeMember:
    case cc::AstNodeDereference:
    case cc::AstNodeUnary:
    case cc::AstNodeCast:
    case cc::AstNodeAddress:
    case cc::AstNodeCompoundLiteral:
    case cc::AstNodeStatementExpression:
    case cc::AstNodeExpression:
    case cc::AstNodeReturn:
        return codegen_expression_has_side_effects(c, x->a);
    case cc::AstNodeIndex:
    case cc::AstNodeBinary:
    case cc::AstNodeLogicalAnd:
    case cc::AstNodeLogicalOr:
    case cc::AstNodeComma:
    case cc::AstNodeComplex:
        return codegen_expression_has_side_effects(c, x->a) ||
               codegen_expression_has_side_effects(c, x->b);
    case cc::AstNodeConditional:
    case cc::AstNodeIf:
        return codegen_expression_has_side_effects(c, x->a) ||
               codegen_expression_has_side_effects(c, x->b) ||
               codegen_expression_has_side_effects(c, x->c);
    case cc::AstNodeDeclaration:
        return codegen_expression_has_side_effects(c, x->b);
    case cc::AstNodeBlock:
    case cc::AstNodeInitializer:
        if (x->op == cc::AstNodeInitializer && x->aux == 1) {
            for (uint32_t i = 0; i < x->c; i++)
                if (codegen_expression_has_side_effects(
                        c, c->lists[x->b + 3 * i + 2]))
                    return true;
            return false;
        }
        for (uint32_t i = 0; i < x->c; i++)
            if (codegen_expression_has_side_effects(c, c->lists[x->b + i]))
                return true;
        return false;
    default:
        return true; /* loops, gotos, labels, va_arg: conservatively yes */
    }
}
} // namespace codegen

} // extern "C++"
