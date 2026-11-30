/*
 * known-bits.c: which bits of an integer expression are known (kbits), and whether a constant fits
 * an inline-asm immediate constraint letter (codegen_constraint_immediate_fits: arm64's I, J, K, L, M, N).
 *
 * kbits fills a known-mask and the values of those bits; it looks through casts, constants, comma,
 * conditional, bitwise operators and shifts, and is conservative: a bit not proven is not known.  Its
 * only user is arm64's inline-asm operand selection (arch/a64/codegen/asm.cpp), which also calls
 * codegen_constraint_immediate_fits; codegen_constraint_immediate_fits is the arm64 meaning of the letters (a64_logical_immediate_is_encodable for the logical-immediate ones).
 */
#include "codegen-internal.h"

VPRIV bool codegen_constraint_immediate_fits(int ch, i128 v)
{
    switch (ch) {
    case 'I':
        return v >= 0 && v <= 4095;
    case 'J':
        return v >= -4095 && v <= 0;
    case 'K':
        return a64_logical_immediate_is_encodable(static_cast<uint64_t>(v),
                                                  0) &&
               v == static_cast<i128>(static_cast<uint32_t>(v));
    case 'L':
        return a64_logical_immediate_is_encodable(static_cast<uint64_t>(v), 1);
    case 'M':
        return v == static_cast<i128>(static_cast<uint32_t>(v));
    case 'N':
        return true;
    case 'i':
    case 'n':
    case 's':
        return true;
    default:
        return false;
    }
}

VPRIV void codegen_expression_known_bits(codegen_context *e, uint32_t n,
                                         uint64_t *k, uint64_t *v)
{
    cc::Context *c = e->compile_context;
    const cc::node *x = N(n);
    int w;
    if (codegen_type_is_integer(c, x->ty)) {
        w = static_cast<int>(codegen_type_size(c, x->ty)) * 8;
    } else {
        w = 0;
    }
    uint64_t wm;
    if (w >= 64) {
        wm = ~0ull;
    } else if (w) {
        wm = (1ull << w) - 1;
    } else {
        wm = 0;
    }
    uint64_t ka, va, kb, vb;

    *k = *v = 0;
    if (!w || w > 64)
        return;
    switch (x->op) {
    case cc::AST_NODE_NUMBER:
        *k = ~0ull;
        *v = static_cast<uint64_t>(c->ipool[x->a]);
        break;
    case cc::AST_NODE_COMMA:
        codegen_expression_known_bits(e, x->b, k, v);
        break;
    case cc::AST_NODE_CAST: {
        const cc::node *a = N(x->a);
        int aw;
        if (codegen_type_is_integer(c, a->ty)) {
            aw = static_cast<int>(codegen_type_size(c, a->ty)) * 8;
        } else {
            aw = 0;
        }

        if (x->aux != cc::AST_CAST_NOP && x->aux != cc::AST_CAST_INTEGER &&
            x->aux != cc::AST_CAST_BOOL)
            return;
        codegen_expression_known_bits(e, x->a, &ka, &va);
        if (!aw || aw > 64)
            return;
        if (x->aux == cc::AST_CAST_BOOL) {
            uint64_t am;
            if (aw >= 64) {
                am = ~0ull;
            } else {
                am = (1ull << aw) - 1;
            }

            *k = ~1ull; /* 0 or 1 */
            if (va & ka & am)
                *k = ~0ull, *v = 1;
            else if ((ka & am) == am)
                *k = ~0ull;
            break;
        }
        if (aw < 64) {
            /* the bits above the source: zero, or copies of its sign bit */
            uint64_t hi = ~((1ull << aw) - 1), sb = 1ull << (aw - 1);

            ka &= ~hi, va &= ~hi;
            if (!codegen_type_is_signed(c, a->ty))
                ka |= hi;
            else if (ka & sb)
                ka |= hi, va |= va & sb ? hi : 0;
        }
        *k = ka, *v = va;
        break;
    }
    case cc::AST_NODE_UNARY:
        if (x->aux != lex::LEX_TOKEN_TILDE)
            return;
        codegen_expression_known_bits(e, x->a, &ka, &va);
        *k = ka, *v = ~va & ka;
        break;
    case cc::AST_NODE_BINARY:
        codegen_expression_known_bits(e, x->a, &ka, &va);
        codegen_expression_known_bits(e, x->b, &kb, &vb);
        switch (x->aux) {
        case lex::
            LEX_TOKEN_AMPERSAND: /* known where both are known or either is a known 0 */
            *k = (ka & kb) | (ka & ~va) | (kb & ~vb);
            *v = va & vb;
            break;
        case lex::
            LEX_TOKEN_PIPE: /* known where both are known or either is a known 1 */
            *k = (ka & kb) | (ka & va) | (kb & vb);
            *v = va | vb;
            break;
        case lex::LEX_TOKEN_CARET:
            *k = ka & kb;
            *v = (va ^ vb) & *k;
            break;
        case lex::LEX_TOKEN_LESS_LESS:
        case lex::LEX_TOKEN_GREATER_GREATER: {
            int bw = static_cast<int>(codegen_type_size(c, N(x->b)->ty)) * 8;
            uint64_t s = vb;

            if (~kb & (bw >= 64 ? ~0ull : (1ull << bw) - 1))
                return; /* an unknown shift count */
            if (bw < 64 && codegen_type_is_signed(c, N(x->b)->ty) &&
                (s >> (bw - 1) & 1))
                return; /* negative */
            if (s >= static_cast<uint64_t>(w))
                return;
            if (x->aux == lex::LEX_TOKEN_LESS_LESS) {
                *k = ka << s | ((1ull << s) - 1);
                *v = va << s;
            } else {
                /* the left operand extended to 64 bits: zeros, or copies of its sign bit */
                uint64_t sb = 1ull << (w - 1);

                ka &= wm, va &= ka;
                if (!codegen_type_is_signed(c, x->ty))
                    ka |= ~wm;
                else if (ka & sb)
                    ka |= ~wm, va |= va & sb ? ~wm : 0;
                if (codegen_type_is_signed(
                        c,
                        x->ty)) { /* arithmetic: the top bit's knowledge moves down */
                    *k = static_cast<uint64_t>(static_cast<int64_t>(ka) >> s);
                    *v = static_cast<uint64_t>(static_cast<int64_t>(va) >> s);
                } else {
                    *k = ka >> s | (s ? ~(~0ull >> s) : 0);
                    *v = va >> s;
                }
            }
            break;
        }
        case lex::LEX_TOKEN_PLUS:
        case lex::LEX_TOKEN_MINUS:
        case lex::LEX_TOKEN_STAR:
            if ((ka & wm) != wm || (kb & wm) != wm)
                return;
            *k = ~0ull;
            if (x->aux == lex::LEX_TOKEN_PLUS) {
                *v = va + vb;
            } else if (x->aux == lex::LEX_TOKEN_MINUS) {
                *v = va - vb;
            } else {
                *v = va * vb;
            }
            break;
        default:
            return;
        }
        break;
    case cc::AST_NODE_CONDITIONAL:
        if (!x->b)
            return;
        codegen_expression_known_bits(e, x->a, &ka, &va);
        {
            const cc::node *cn = N(x->a);
            int cw;
            if (codegen_type_is_integer(c, cn->ty)) {
                cw = static_cast<int>(codegen_type_size(c, cn->ty)) * 8;
            } else {
                cw = 0;
            }
            uint64_t cm;
            if (cw >= 64) {
                cm = ~0ull;
            } else if (cw) {
                cm = (1ull << cw) - 1;
            } else {
                cm = 0;
            }

            if (cm && (va & ka & cm)) {
                codegen_expression_known_bits(e, x->b, k, v);
                break;
            }
            if (cm && (ka & cm) == cm) {
                codegen_expression_known_bits(e, x->c, k, v);
                break;
            }
        }
        codegen_expression_known_bits(e, x->b, &ka, &va);
        codegen_expression_known_bits(e, x->c, &kb, &vb);
        *k = ka & kb & ~(va ^ vb);
        *v = va & *k;
        break;
    default:
        return;
    }
    *k &= wm, *v &= *k;
}
