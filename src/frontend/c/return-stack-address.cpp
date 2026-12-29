/* vcc front end: -Wreturn-stack-address and clang's printing of a compound literal */
module;

#include <array>
#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* clang's printing of a compound literal's initializer list from its source "(type){...}":
   tokens joined, ", " after commas, spaces around binary operators, none inside braces */
static size_t return_stack_address_compound_literal_text(const char *t,
                                                         size_t len, char *buf,
                                                         size_t n)
{
    size_t i = 0, k = 0;
    int depth = 0;
    char prev =
        0; /* 'v' after an operand, 'o' after an operator or '{' '(' ',' */

    if (!t)
        return 0;
    /* skip "(type)" */
    for (; i < len; i++) {
        if (t[i] == '(')
            depth++;
        else if (t[i] == ')' && --depth == 0) {
            i++;
            break;
        }
    }
    while (i < len && t[i] != '{')
        i++;
    while (i < len && k + 4 < n) {
        char ch = t[i];

        if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') {
            i++;
            continue;
        }
        if (ch == '"' || ch == '\'') {
            size_t s0 = i++;

            while (i < len && t[i] != ch) {
                if (t[i] == '\\') {
                    i += 2;
                } else {
                    i += 1;
                }
            }
            i++;
            common::keep_min(i, len);
            if (k + (i - s0) + 2 >= n)
                break;
            memcpy(buf + k, t + s0, i - s0), k += i - s0;
            prev = 'v';
            continue;
        }
        if (isalnum(static_cast<unsigned char>(ch)) || ch == '_' || ch == '.') {
            while (i < len && k + 2 < n &&
                   (isalnum(static_cast<unsigned char>(t[i])) || t[i] == '_' ||
                    t[i] == '.'))
                buf[k++] = t[i++];
            prev = 'v';
            continue;
        }
        if (ch == ',') {
            buf[k++] = ',', buf[k++] = ' ', i++, prev = 'o';
            continue;
        }
        if (ch == '{' || ch == '(' || ch == '[') {
            buf[k++] = ch, i++, prev = 'o';
            continue;
        }
        if (ch == '}' || ch == ')' || ch == ']') {
            buf[k++] = ch, i++, prev = 'v';
            continue;
        }
        {
            /* an operator: up to 3 characters */
            size_t m = 1;

            while (m < 3 && i + m < len && strchr("+-*/%<>=!&|^", t[i + m]) &&
                   strchr("<>=!&|+-", t[i + m - 1]))
                m++;
            if (prev == 'v') { /* binary */
                buf[k++] = ' ';
                memcpy(buf + k, t + i, m), k += m;
                buf[k++] = ' ';
            } else {
                memcpy(buf + k, t + i, m), k += m;
            }
            i += m, prev = 'o';
        }
    }
    return k;
}

/* clang's -Wreturn-stack-address: the address of a local or parameter returned (addr: e's address is taken) */
void return_stack_address_check(cc::Context *c, uint32_t e, bool addr)
{
    while (e) {
        const cc::Node *x = cc::node_at(c, e);

        switch (x->op) {
        case cc::AstNodeCast:
            if (x->aux == cc::AstCastArrayDecay) {
                e = x->a, addr = true; /* an array's address */
                continue;
            }
            if (addr && x->aux != cc::AstCastNop)
                return;
            e = x->a;
            continue;
        case cc::AstNodeConditional:
            if (x->b)
                cc::return_stack_address_check(c, x->b, addr);
            e = x->c;
            continue;
        case cc::AstNodeAddress:
            if (addr)
                return;
            e = x->a, addr = true;
            continue;
        case cc::AstNodeMember:
            if (!addr)
                return;
            e = x->a; /* s.m: s's storage */
            continue;
        case cc::AstNodeIndex:
            if (!addr)
                return;
            e = x->a, addr = false; /* x[i]: the address x is */
            continue;
        case cc::AstNodeCompoundLiteral: {
            const cc::Sym *y = &c->syms[x->b];
            diag::Span r = cc::node_range(c, e);
            size_t len = 0;
            const char *t = nullptr;
            std::array<char, 256> buf;
            size_t k = 0;

            if (!addr || !x->b || y->depth == 0 ||
                y->sc == cc::AstStorageStatic)
                return;
            t = pp::source_text(c->p, r.b, r.e, &len);
            k = cc::return_stack_address_compound_literal_text(
                t, len, buf.data(), sizeof buf);
            cc::report_warning(c, "return-stack-address", true, nullptr, r.b,
                               &r, 1, nullptr, 0,
                               "address of stack memory associated with "
                               "compound literal '%.*s' returned",
                               static_cast<int>(k), buf.data());
            return;
        }
        case cc::AstNodeVariable: {
            const cc::Sym *y = &c->syms[x->a];
            diag::Span r = cc::node_range(c, e);

            if (!addr || y->kind != cc::AstSymbolVariable || y->depth == 0 ||
                y->sc == cc::AstStorageStatic ||
                y->sc == cc::AstStorageExtern ||
                (y->flags & cc::AstSymbolFlagGlobal))
                return;
            cc::report_warning(
                c, "return-stack-address", true, nullptr, r.b, &r, 1, nullptr,
                0, "address of stack memory associated with %s '%.*s' returned",
                y->flags & cc::AstSymbolFlagParameter ? "parameter"
                                                      : "local variable",
                cc::identifier_length(y->name), cc::identifier_string(y->name));
            return;
        }
        default:
            return;
        }
    }
}

} // namespace cc

} // extern "C++"
