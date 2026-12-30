/* Pure constant control decisions. Each accepted AST form proves that every
 * evaluated operand is effect-free. Unknown forms stop immediately; dead
 * short-circuit operands are never inspected. There is no AST mutation,
 * side-effect scan, or whole-expression cc_eval pass. Target constant_p
 * callbacks retain their existing policy, including A64 dry generation with
 * rollback; this helper never commits target instructions.
 */
module;

#include <stdint.h>
#include <string.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

/* Only representation-preserving string/function decay is stripped. Dropping
 * arbitrary casts could incorrectly fold a truncation or address conversion. */
static uint32_t em_control_decay(cc::Unit *c, uint32_t n)
{
    unsigned left = 16;

    while (left-- && ast_node(c, n)->op == cc::AstNodeKind::Cast &&
           (ast_node(c, n)->cast_kind() == cc::AstCastKind::Nop ||
            ast_node(c, n)->cast_kind() == cc::AstCastKind::ArrayDecay ||
            ast_node(c, n)->cast_kind() == cc::AstCastKind::FunctionDecay ||
            (ast_node(c, n)->cast_kind() == cc::AstCastKind::PointerToPointer &&
             codegen_type_is_pointer(c, ast_node(c, n)->ty) &&
             codegen_type_is_pointer(c, ast_node(c, ast_node(c, n)->a)->ty) &&
             cc::ast_type_unqualified(ast_type(c, ast_node(c, n)->ty)->base) ==
                 cc::ast_type_unqualified(
                     ast_type(c, ast_node(c, ast_node(c, n)->a)->ty)->base))))
        n = ast_node(c, n)->a;
    return n;
}

bool em_const_strcmp(cc::Unit *c, uint32_t n, I128 *value)
{
    const cc::Node *x = ast_node(c, n);
    uint32_t fn = 0, a = 0, b = 0;

    if (x->op != cc::AstNodeKind::Call || x->c != 2)
        return false;
    fn = em_control_decay(c, x->a);
    if (ast_node(c, fn)->op != cc::AstNodeKind::Variable ||
        c->syms[ast_node(c, fn)->a].kind != cc::AstSymbolKind::Builtin ||
        cc::builtin_library_kind(c->syms[ast_node(c, fn)->a].val) !=
            cc::LibraryKind::Strcmp)
        return false;
    a = em_control_decay(c, c->lists[x->b]);
    b = em_control_decay(c, c->lists[x->b + 1]);
    if (ast_node(c, a)->op != cc::AstNodeKind::String ||
        ast_node(c, b)->op != cc::AstNodeKind::String ||
        c->strs[ast_node(c, a)->a].esz != 1 ||
        c->strs[ast_node(c, b)->a].esz != 1)
        return false;
    int r = strcmp(c->strs[ast_node(c, a)->a].s, c->strs[ast_node(c, b)->a].s);
    if (r < 0) {
        *value = -1;
    } else {
        *value = static_cast<I128>(r > 0);
    }
    return true;
}

static bool em_control_int(CodegenContext *e, uint32_t n,
                           int (*constant_p)(CodegenContext *, uint32_t),
                           unsigned *left, I128 *out)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n);
    I128 a = 0;

    if (!*left || !codegen_type_is_integer(c, x->ty) ||
        codegen_type_is_bitint(c, x->ty))
        return false;
    --*left;
    switch (x->op) {
    case cc::AstNodeKind::Number:
        *out = codegen_integer_truncate(c, c->ipool[x->a], x->ty);
        return true;
    case cc::AstNodeKind::Variable:
        if (c->syms[x->a].kind != cc::AstSymbolKind::Enumerator)
            return false;
        *out = codegen_integer_truncate(c, c->syms[x->a].val, x->ty);
        return true;
    case cc::AstNodeKind::Call:
        return em_const_strcmp(c, n, out);
    case cc::AstNodeKind::Builtin:
        if (x->builtin_id() != cc::BuiltinId::ConstantP || !constant_p ||
            x->c != 1)
            return false;
        a = constant_p(e, c->lists[x->b]);
        if (a < 0)
            return false;
        *out = a != 0;
        return true;
    case cc::AstNodeKind::Cast:
        if (x->cast_kind() != cc::AstCastKind::Integer &&
            x->cast_kind() != cc::AstCastKind::Nop &&
            x->cast_kind() != cc::AstCastKind::Bool)
            return false;
        if (!em_control_int(e, x->a, constant_p, left, &a))
            return false;
        if (x->cast_kind() == cc::AstCastKind::Bool) {
            *out = static_cast<I128>(a != 0);
        } else {
            *out = codegen_integer_truncate(c, a, x->ty);
        }
        return true;
    case cc::AstNodeKind::Unary:
        if (x->aux != lex::LexTokenExclamation ||
            !em_control_int(e, x->a, constant_p, left, &a))
            return false;
        *out = !a;
        return true;
    case cc::AstNodeKind::LogicalAnd:
    case cc::AstNodeKind::LogicalOr:
        if (!em_control_int(e, x->a, constant_p, left, &a))
            return false;
        if ((x->op == cc::AstNodeKind::LogicalAnd && !a) ||
            (x->op == cc::AstNodeKind::LogicalOr && a)) {
            *out = a != 0;
            return true;
        }
        if (!em_control_int(e, x->b, constant_p, left, &a))
            return false;
        *out = a != 0;
        return true;
    default:
        return false;
    }
}

int em_const_truth(CodegenContext *e, uint32_t n,
                   int (*constant_p)(CodegenContext *, uint32_t))
{
    unsigned left = 64;
    I128 value = 0;

    if (n && em_control_int(e, n, constant_p, &left, &value)) {
        return static_cast<int>(value != 0);
    }
    return -1;
}
} // namespace codegen

} // extern "C++"
