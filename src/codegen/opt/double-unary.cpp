/*
 * double-unary.c: -(-x) and ~(~x) are x, for 4- and 8-byte integers of one type.
 *
 * em_double_unary(e, n) returns the inner operand node, or 0.  Only at -O1 and up.  Used by the
 * shared walker and arm64's expression code, which then generate the operand alone.
 */
module;

#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

uint32_t em_double_unary(CodegenContext *e, uint32_t n)
{
    cc::Unit *c = e->compile_context;
    const cc::Node *x = ast_node(c, n), *inner = nullptr, *operand = nullptr;
    uint64_t size = 0;

    if (!e->unit->options->opt || e->unit->cleanups_disabled ||
        x->op != cc::AstNodeKind::Unary ||
        (x->aux != lex::LexTokenMinus && x->aux != lex::LexTokenTilde))
        return 0;
    inner = ast_node(c, x->a);
    if (inner->op != cc::AstNodeKind::Unary || inner->aux != x->aux)
        return 0;
    operand = ast_node(c, inner->a);
    if (cc::ast_type_unqualified(x->ty) !=
            cc::ast_type_unqualified(inner->ty) ||
        cc::ast_type_unqualified(x->ty) !=
            cc::ast_type_unqualified(operand->ty) ||
        !codegen_type_is_integer(c, x->ty) || codegen_type_is_bitint(c, x->ty))
        return 0;
    size = codegen_type_size(c, x->ty);
    if (size == 4 || size == 8) {
        return inner->a;
    }
    return 0;
}
} // namespace codegen

} // extern "C++"
