/*
 * expression-effects.c: codegen_expression_casts_strip and codegen_expression_has_side_effects: what evaluating an expression does.
 *
 * codegen_expression_has_side_effects follows clang's Expr::HasSideEffects, with "possible" effects counted: calls, writes,
 * increments, inline asm, volatile and atomic accesses, and the builtins that store or trap.  The
 * answer errs towards true (loops, gotos, unknown nodes: yes), so callers use it only to prove that
 * dropping or reordering an expression is safe, never to find dead code from a `false`.  Used by the
 * shared walker, the prepass and the arm64, x86-64 and wasm emitters.
 */
#include "codegen-internal.h"

VPRIV uint32_t codegen_expression_casts_strip(cc::Context *c, uint32_t n)
{
    while (N(n)->op == cc::AST_NODE_CAST)
        n = N(n)->a;
    return n;
}

/* clang's Expr::HasSideEffects (with possible effects): calls, writes, volatile reads */
VPRIV bool codegen_expression_has_side_effects(cc::Context *c, uint32_t n)
{
    const cc::node *x;

    if (!n)
        return false;
    x = N(n);
    if (((AST_QUALIFIED_TYPE_QUALIFIERS(x->ty) & cc::AST_QUALIFIER_VOLATILE) ||
         (T(c, x->ty)->flags & cc::AST_TYPE_FLAG_ATOMIC)) &&
        (x->op == cc::AST_NODE_VARIABLE || x->op == cc::AST_NODE_DEREFERENCE ||
         x->op == cc::AST_NODE_MEMBER || x->op == cc::AST_NODE_INDEX))
        return true;
    switch (x->op) {
    case cc::AST_NODE_NUMBER:
    case cc::AST_NODE_FLOAT_NUMBER:
    case cc::AST_NODE_STRING:
    case cc::AST_NODE_VARIABLE:
    case cc::AST_NODE_ZERO:
    case cc::AST_NODE_LABEL_ADDRESS:
        return false;
    case cc::AST_NODE_CALL:
    case cc::AST_NODE_ASSIGN:
    case cc::AST_NODE_PRE_INCREMENT:
    case cc::AST_NODE_PRE_DECREMENT:
    case cc::AST_NODE_POST_INCREMENT:
    case cc::AST_NODE_POST_DECREMENT:
    case cc::AST_NODE_ASM:
        return true;
    case cc::AST_NODE_BUILTIN:
        switch (x->aux) {
        case cc::CC_BUILTIN_VA_START:
        case cc::CC_BUILTIN_VA_COPY:
        case cc::CC_BUILTIN_VA_END:
        case cc::CC_BUILTIN_ALLOCA:
        case cc::CC_BUILTIN_TRAP:
        case cc::CC_BUILTIN_DEBUGTRAP:
        case cc::CC_BUILTIN_UNREACHABLE:
        case cc::CC_BUILTIN_ADD_OVERFLOW:
        case cc::CC_BUILTIN_SUB_OVERFLOW:
        case cc::CC_BUILTIN_MUL_OVERFLOW: /* store the result */
        case cc::CC_BUILTIN_ADDC:
        case cc::CC_BUILTIN_SUBC:
            return true;
        default:
            if (x->aux >= cc::CC_BUILTIN_ATOMIC_LOAD_N &&
                x->aux <= cc::CC_BUILTIN_ATOMIC_SIGNAL_FENCE)
                return true;
            if (x->aux == cc::CC_BUILTIN_CONSTANT_P)
                return false; /* its operand is not evaluated */
            if (x->aux >= cc::CC_BUILTIN_ARM_NOP &&
                x->aux <= cc::CC_BUILTIN_ARM_TRAP)
                return true;
            for (uint32_t i = 0; i < x->c; i++)
                if (codegen_expression_has_side_effects(c, c->lists[x->b + i]))
                    return true;
            return false;
        }
    case cc::AST_NODE_MEMBER:
    case cc::AST_NODE_DEREFERENCE:
    case cc::AST_NODE_UNARY:
    case cc::AST_NODE_CAST:
    case cc::AST_NODE_ADDRESS:
    case cc::AST_NODE_COMPOUND_LITERAL:
    case cc::AST_NODE_STATEMENT_EXPRESSION:
    case cc::AST_NODE_EXPRESSION:
    case cc::AST_NODE_RETURN:
        return codegen_expression_has_side_effects(c, x->a);
    case cc::AST_NODE_INDEX:
    case cc::AST_NODE_BINARY:
    case cc::AST_NODE_LOGICAL_AND:
    case cc::AST_NODE_LOGICAL_OR:
    case cc::AST_NODE_COMMA:
    case cc::AST_NODE_COMPLEX:
        return codegen_expression_has_side_effects(c, x->a) ||
               codegen_expression_has_side_effects(c, x->b);
    case cc::AST_NODE_CONDITIONAL:
    case cc::AST_NODE_IF:
        return codegen_expression_has_side_effects(c, x->a) ||
               codegen_expression_has_side_effects(c, x->b) ||
               codegen_expression_has_side_effects(c, x->c);
    case cc::AST_NODE_DECLARATION:
        return codegen_expression_has_side_effects(c, x->b);
    case cc::AST_NODE_BLOCK:
    case cc::AST_NODE_INITIALIZER:
        if (x->op == cc::AST_NODE_INITIALIZER && x->aux == 1) {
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
