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
    while (ast_node(c, n)->op == cc::AstNodeKind::Cast)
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
        (x->op == cc::AstNodeKind::Variable ||
         x->op == cc::AstNodeKind::Dereference ||
         x->op == cc::AstNodeKind::Member || x->op == cc::AstNodeKind::Index))
        return true;
    switch (x->op) {
    case cc::AstNodeKind::Number:
    case cc::AstNodeKind::FloatNumber:
    case cc::AstNodeKind::String:
    case cc::AstNodeKind::Variable:
    case cc::AstNodeKind::Zero:
    case cc::AstNodeKind::LabelAddress:
        return false;
    case cc::AstNodeKind::Call:
    case cc::AstNodeKind::Assign:
    case cc::AstNodeKind::PreIncrement:
    case cc::AstNodeKind::PreDecrement:
    case cc::AstNodeKind::PostIncrement:
    case cc::AstNodeKind::PostDecrement:
    case cc::AstNodeKind::Asm:
        return true;
    case cc::AstNodeKind::Builtin:
        switch (x->builtin_id()) {
        case cc::BuiltinId::VaStart:
        case cc::BuiltinId::VaCopy:
        case cc::BuiltinId::VaEnd:
        case cc::BuiltinId::Alloca:
        case cc::BuiltinId::Trap:
        case cc::BuiltinId::Debugtrap:
        case cc::BuiltinId::ClearCache:
        case cc::BuiltinId::Unreachable:
        case cc::BuiltinId::AddOverflow:
        case cc::BuiltinId::SubOverflow:
        case cc::BuiltinId::MulOverflow: /* store the result */
        case cc::BuiltinId::Addc:
        case cc::BuiltinId::Subc:
            return true;
        default:
            if (x->builtin_id() >= cc::BuiltinId::AtomicLoadN &&
                x->builtin_id() <= cc::BuiltinId::AtomicSignalFence)
                return true;
            if (x->builtin_id() == cc::BuiltinId::ConstantP)
                return false; /* its operand is not evaluated */
            if (x->builtin_id() >= cc::BuiltinId::ArmNop &&
                x->builtin_id() <= cc::BuiltinId::ArmTrap)
                return true;
            for (uint32_t i = 0; i < x->c; i++)
                if (codegen_expression_has_side_effects(c, c->lists[x->b + i]))
                    return true;
            return false;
        }
    case cc::AstNodeKind::Member:
    case cc::AstNodeKind::Dereference:
    case cc::AstNodeKind::Unary:
    case cc::AstNodeKind::Cast:
    case cc::AstNodeKind::Address:
    case cc::AstNodeKind::CompoundLiteral:
    case cc::AstNodeKind::StatementExpression:
    case cc::AstNodeKind::Expression:
    case cc::AstNodeKind::Return:
        return codegen_expression_has_side_effects(c, x->a);
    case cc::AstNodeKind::Index:
    case cc::AstNodeKind::Binary:
    case cc::AstNodeKind::LogicalAnd:
    case cc::AstNodeKind::LogicalOr:
    case cc::AstNodeKind::Comma:
    case cc::AstNodeKind::Complex:
        return codegen_expression_has_side_effects(c, x->a) ||
               codegen_expression_has_side_effects(c, x->b);
    case cc::AstNodeKind::Conditional:
    case cc::AstNodeKind::If:
        return codegen_expression_has_side_effects(c, x->a) ||
               codegen_expression_has_side_effects(c, x->b) ||
               codegen_expression_has_side_effects(c, x->c);
    case cc::AstNodeKind::Declaration:
        return codegen_expression_has_side_effects(c, x->b);
    case cc::AstNodeKind::Block:
    case cc::AstNodeKind::Initializer:
        if (x->op == cc::AstNodeKind::Initializer && x->aux == 1) {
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
