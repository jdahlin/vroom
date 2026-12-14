/* Pure constant control decisions. Each accepted AST form proves that every
 * evaluated operand is effect-free. Unknown forms stop immediately; dead
 * short-circuit operands are never inspected. There is no AST mutation,
 * side-effect scan, or whole-expression cc_eval pass. Target constant_p
 * callbacks retain their existing policy, including A64 dry generation with
 * rollback; this helper never commits target instructions.
 */
#include "../codegen-internal.h"
namespace codegen
{

/* Only representation-preserving string/function decay is stripped. Dropping
 * arbitrary casts could incorrectly fold a truncation or address conversion. */
static uint32_t em_control_decay(cc::Context *c, uint32_t n)
{
    unsigned left = 16;

    while (left-- && N(n)->op == cc::AstNodeCast &&
           (N(n)->aux == cc::AstCastNop || N(n)->aux == cc::AstCastArrayDecay ||
            N(n)->aux == cc::AstCastFunctionDecay ||
            (N(n)->aux == cc::AstCastPointerToPointer &&
             codegen_type_is_pointer(c, N(n)->ty) &&
             codegen_type_is_pointer(c, N(N(n)->a)->ty) &&
             AST_QUALIFIED_TYPE_UNQUALIFIED(T(c, N(n)->ty)->base) ==
                 AST_QUALIFIED_TYPE_UNQUALIFIED(T(c, N(N(n)->a)->ty)->base))))
        n = N(n)->a;
    return n;
}

VPRIV bool em_const_strcmp(cc::Context *c, uint32_t n, I128 *value)
{
    const cc::Node *x = N(n);
    uint32_t fn = 0, a = 0, b = 0;

    if (x->op != cc::AstNodeCall || x->c != 2)
        return false;
    fn = em_control_decay(c, x->a);
    if (N(fn)->op != cc::AstNodeVariable ||
        c->syms[N(fn)->a].kind != cc::AstSymbolBuiltin ||
        cc::builtin_library_kind(c->syms[N(fn)->a].val) !=
            cc::CcLibraryKindStrcmp)
        return false;
    a = em_control_decay(c, c->lists[x->b]);
    b = em_control_decay(c, c->lists[x->b + 1]);
    if (N(a)->op != cc::AstNodeString || N(b)->op != cc::AstNodeString ||
        c->strs[N(a)->a].esz != 1 || c->strs[N(b)->a].esz != 1)
        return false;
    int r = strcmp(c->strs[N(a)->a].s, c->strs[N(b)->a].s);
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
    cc::Context *c = e->compile_context;
    const cc::Node *x = N(n);
    I128 a = 0;

    if (!*left || !codegen_type_is_integer(c, x->ty) ||
        codegen_type_is_bitint(c, x->ty))
        return false;
    --*left;
    switch (x->op) {
    case cc::AstNodeNumber:
        *out = codegen_integer_truncate(c, c->ipool[x->a], x->ty);
        return true;
    case cc::AstNodeVariable:
        if (c->syms[x->a].kind != cc::AstSymbolEnumerator)
            return false;
        *out = codegen_integer_truncate(c, c->syms[x->a].val, x->ty);
        return true;
    case cc::AstNodeCall:
        return em_const_strcmp(c, n, out);
    case cc::AstNodeBuiltin:
        if (x->aux != cc::CcBuiltinConstantP || !constant_p || x->c != 1)
            return false;
        a = constant_p(e, c->lists[x->b]);
        if (a < 0)
            return false;
        *out = a != 0;
        return true;
    case cc::AstNodeCast:
        if (x->aux != cc::AstCastInteger && x->aux != cc::AstCastNop &&
            x->aux != cc::AstCastBool)
            return false;
        if (!em_control_int(e, x->a, constant_p, left, &a))
            return false;
        if (x->aux == cc::AstCastBool) {
            *out = static_cast<I128>(a != 0);
        } else {
            *out = codegen_integer_truncate(c, a, x->ty);
        }
        return true;
    case cc::AstNodeUnary:
        if (x->aux != lex::LexTokenExclamation ||
            !em_control_int(e, x->a, constant_p, left, &a))
            return false;
        *out = !a;
        return true;
    case cc::AstNodeLogicalAnd:
    case cc::AstNodeLogicalOr:
        if (!em_control_int(e, x->a, constant_p, left, &a))
            return false;
        if ((x->op == cc::AstNodeLogicalAnd && !a) ||
            (x->op == cc::AstNodeLogicalOr && a)) {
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

VPRIV int em_const_truth(CodegenContext *e, uint32_t n,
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
