/* vcc front end: types spelled as clang does in diagnostics, and as C for the layout checks */
#include <array>
#include "cc-internal.h"
#include "common/buffer.h"
#include "common/fail.h"

namespace cc
{

CC_PRIVATE const char *type_integer_name(int k)
{
    switch (k) {
    case cc::AST_TYPE_BOOL:
        return "_Bool";
    case cc::AST_TYPE_CHAR:
        return "char";
    case cc::AST_TYPE_SIGNED_CHAR:
        return "signed char";
    case cc::AST_TYPE_UNSIGNED_CHAR:
        return "unsigned char";
    case cc::AST_TYPE_SHORT:
        return "short";
    case cc::AST_TYPE_UNSIGNED_SHORT:
        return "unsigned short";
    case cc::AST_TYPE_INT:
        return "int";
    case cc::AST_TYPE_UNSIGNED_INT:
        return "unsigned int";
    case cc::AST_TYPE_LONG:
        return "long";
    case cc::AST_TYPE_UNSIGNED_LONG:
        return "unsigned long";
    case cc::AST_TYPE_LONG_LONG:
        return "long long";
    case cc::AST_TYPE_UNSIGNED_LONG_LONG:
        return "unsigned long long";
    case cc::AST_TYPE_INT128:
        return "__int128";
    case cc::AST_TYPE_UINT128:
        return "unsigned __int128";
    default:
        return nullptr;
    }
}

/* C spelling of a type for the checks (*ok = false if it cannot be named) */
/* a type spelling: 4096 bytes on the stack; a longer one fails the job */
#define SPELLING(name)                                                         \
    char name##_bytes[4096];                                                   \
    common::Buffer name;                                                       \
    common::buffer_fixed(&name, name##_bytes, sizeof(name##_bytes))

static void type_qualifiers_spell(common::Buffer *b, int q)
{
    if (q & cc::AST_QUALIFIER_CONST)
        common::buffer_string_append(b, "const ");
    if (q & cc::AST_QUALIFIER_VOLATILE)
        common::buffer_string_append(b, "volatile ");
    if (q & cc::AST_QUALIFIER_RESTRICT)
        common::buffer_string_append(b, "restrict ");
}

/* out = spelling of t around the declarator text inner */
CC_PRIVATE void type_spell(cc::Context *c, cc::ast_qualified_type t,
                           const char *inner, common::Buffer *out, bool *ok)
{
    const cc::ctype *x = AST_TYPE(c, t);
    SPELLING(b);

    if (port::
            stack_guard_low()) /* int ******...*x spells one pointer per frame */
        cc::report_fatal(c, cc::tok(c)->loc, "type nested too deeply");
    if (x->kind == cc::AST_TYPE_ARRAY && c->valist_tag &&
        AST_TYPE(c, c->t_valist)->canon == x->canon) {
        /* x86-64's __va_list_tag[1] is spelled by its typedef, the struct as itself */
        cc::type_qualifiers_spell(&b, AST_QUALIFIED_TYPE_QUALIFIERS(t));
        common::buffer_string_append(&b, "__builtin_va_list");
        if (inner[0]) {
            common::buffer_string_append(&b, " ");
            common::buffer_string_append(&b, inner);
        }
        common::buffer_append(out, b.p, b.n);
        return;
    }
    switch (x->kind) {
    case cc::AST_TYPE_SVE_BUILTIN:
        cc::type_qualifiers_spell(&b, AST_QUALIFIED_TYPE_QUALIFIERS(t));
        common::buffer_append(
            &b, cc::identifier_string(x->aux),
            static_cast<size_t>(cc::identifier_length(x->aux)));
        if (inner[0]) {
            common::buffer_string_append(&b, " ");
            common::buffer_string_append(&b, inner);
        }
        common::buffer_append(out, b.p, b.n);
        return;
    case cc::AST_TYPE_POINTER: {
        SPELLING(in);
        const cc::ctype *bt = AST_TYPE(c, x->base);
        /* __builtin_va_list * (x86-64: an array spelled by its typedef) */
        bool wrap = (bt->kind == cc::AST_TYPE_ARRAY &&
                     !(c->valist_tag &&
                       AST_TYPE(c, c->t_valist)->canon == bt->canon)) ||
                    bt->kind == cc::AST_TYPE_FUNCTION;

        if (wrap)
            common::buffer_string_append(
                &in, x->flags & cc::AST_TYPE_FLAG_BLOCK ? "(^" : "(*");
        else
            common::buffer_string_append(
                &in, x->flags & cc::AST_TYPE_FLAG_BLOCK ? "^" : "*");
        if (AST_QUALIFIED_TYPE_QUALIFIERS(
                t)) { /* clang: "int *const", "int *const *", "int *const p" */
            cc::type_qualifiers_spell(&in, AST_QUALIFIED_TYPE_QUALIFIERS(t));
            if (!inner[0] && in.n && in.p[in.n - 1] == ' ')
                in.p[--in.n] = 0;
        }
        common::buffer_string_append(&in, inner);
        if (wrap)
            common::buffer_string_append(&in, ")");
        cc::type_spell(c, x->base, in.p, out, ok);
        return;
    }
    case cc::AST_TYPE_ARRAY: {
        SPELLING(in);
        std::array<char, 32> n;

        common::buffer_string_append(&in, inner);
        if (x->flags & (cc::AST_TYPE_FLAG_INCOMPLETE | cc::AST_TYPE_FLAG_VLA))
            common::buffer_string_append(&in, "[]");
        else {
            snprintf(
                n.data(), sizeof(n), "[%llu]",
                static_cast<unsigned long long>(cc::type_array_length(c, t)));
            common::buffer_string_append(&in, n.data());
        }
        cc::type_spell(
            c,
            AST_QUALIFIED_TYPE(AST_QUALIFIED_TYPE_INDEX(x->base),
                               AST_QUALIFIED_TYPE_QUALIFIERS(x->base) |
                                   AST_QUALIFIED_TYPE_QUALIFIERS(t)),
            in.p, out, ok);
        return;
    }
    case cc::AST_TYPE_FUNCTION: {
        SPELLING(in);

        common::buffer_string_append(&in, inner);
        common::buffer_string_append(&in, "(");
        if (x->flags & cc::AST_TYPE_FLAG_NO_PROTOTYPE) {
        } else if (!x->n && !(x->flags & cc::AST_TYPE_FLAG_VARIADIC)) {
            common::buffer_string_append(&in, "void");
        } else {
            for (uint32_t i = 0; i < x->n; i++) {
                SPELLING(p);

                if (i)
                    common::buffer_string_append(&in, ", ");
                cc::type_spell(c, c->params[x->aux + i], "", &p, ok);
                common::buffer_append(&in, p.p, p.n);
            }
            if (x->flags & cc::AST_TYPE_FLAG_VARIADIC)
                common::buffer_string_append(&in, ", ...");
        }
        common::buffer_string_append(&in, ")");
        if (x->ext) /* x86-64: the other calling convention, as clang prints it */
            common::buffer_string_append(
                &in, x->ext == cc::CC_FNABI_MS ? " __attribute__((ms_abi))"
                                               : " __attribute__((sysv_abi))");
        x = AST_TYPE(c, t);
        cc::type_spell(c, x->base, in.p, out, ok);
        return;
    }
    case cc::AST_TYPE_VECTOR: {
        /* clang without the typedef: __attribute__((__vector_size__(4 * sizeof(int)))) int */
        SPELLING(el);
        std::array<char, 96> n;
        uint32_t td = 0;

        cc::type_spell(c, x->base, "", &el, ok);
        /* clang keeps the typedef name (vcc: the first typedef of this vector type) */
        for (uint32_t i = 1; i < c->nsym && !td; i++)
            if (c->syms[i].kind == cc::AST_SYMBOL_TYPEDEF && c->syms[i].name &&
                AST_QUALIFIED_TYPE_INDEX(c->syms[i].ty) ==
                    AST_QUALIFIED_TYPE_INDEX(t) &&
                !AST_QUALIFIED_TYPE_QUALIFIERS(c->syms[i].ty))
                td = i;
        cc::type_qualifiers_spell(&b, AST_QUALIFIED_TYPE_QUALIFIERS(t));
        if (td) {
            common::buffer_append(
                &b, cc::identifier_string(c->syms[td].name),
                static_cast<size_t>(cc::identifier_length(c->syms[td].name)));
            if (inner[0]) {
                common::buffer_string_append(&b, " ");
                common::buffer_string_append(&b, inner);
            } else { /* \x01: the diagnostic printer closes the quote before it */
                snprintf(n.data(), sizeof(n), "\x01(vector of %u '", x->n);
                common::buffer_string_append(&b, n.data());
                common::buffer_append(&b, el.p, el.n);
                common::buffer_string_append(&b, "' values)");
            }
            common::buffer_append(out, b.p, b.n);
            *ok = false;
            return;
        }
        snprintf(n.data(), sizeof(n),
                 "__attribute__((__vector_size__(%llu * sizeof(",
                 static_cast<unsigned long long>(cc::type_size(c, t) /
                                                 cc::type_size(c, x->base)));
        common::buffer_string_append(&b, n.data());
        common::buffer_append(&b, el.p, el.n);
        common::buffer_string_append(&b, ")))) ");
        common::buffer_append(&b, el.p, el.n);
        if (inner[0]) {
            common::buffer_string_append(&b, " ");
            common::buffer_string_append(&b, inner);
        }
        common::buffer_append(out, b.p, b.n);
        *ok = false; /* not a spelling layout checks can use */
        return;
    }
    default:
        break;
    }
    cc::type_qualifiers_spell(&b, AST_QUALIFIED_TYPE_QUALIFIERS(t));
    switch (x->kind) {
    case cc::AST_TYPE_VOID:
        common::buffer_string_append(&b, "void");
        break;
    case cc::AST_TYPE_BFLOAT16:
        common::buffer_string_append(&b, "__bf16");
        break;
    case cc::AST_TYPE_FLOAT16:
        common::buffer_string_append(&b, "_Float16");
        break;
    case cc::AST_TYPE_FLOAT:
        common::buffer_string_append(&b, "float");
        break;
    case cc::AST_TYPE_DOUBLE:
        common::buffer_string_append(&b, "double");
        break;
    case cc::AST_TYPE_LONG_DOUBLE:
        common::buffer_string_append(&b, "long double");
        break;
    case cc::AST_TYPE_FLOAT128:
        common::buffer_string_append(&b, "__float128");
        break;
    case cc::AST_TYPE_STRUCT:
    case cc::AST_TYPE_UNION:
    case cc::AST_TYPE_ENUM: {
        const cc::tag *r = &c->tags[x->aux];
        std::array<char, 256> nb;

        if (x->aux == c->valist_tag && c->valist_tag) {
            common::buffer_string_append(&b, AST_TYPE_KIND(c, c->t_valist) ==
                                                     cc::AST_TYPE_ARRAY
                                                 ? "struct __va_list_tag"
                                                 : "__builtin_va_list");
        } else if (r->name) {
            uint32_t s = cc::tag_lookup(c, r->name);

            if (!s || static_cast<uint32_t>(c->syms[s].val) != x->aux)
                *ok = false;
            snprintf(nb.data(), sizeof(nb), "%s %.*s",
                     x->kind == cc::AST_TYPE_STRUCT  ? "struct"
                     : x->kind == cc::AST_TYPE_UNION ? "union"
                                                     : "enum",
                     CC_IDENTIFIER(r->name));
            common::buffer_string_append(&b, nb.data());
        } else if (r->typedef_name) {
            uint32_t s = cc::symbol_lookup(c, r->typedef_name);

            if (!s || c->syms[s].kind != cc::AST_SYMBOL_TYPEDEF ||
                AST_TYPE(c, c->syms[s].ty)->canon != AST_TYPE(c, t)->canon)
                *ok = false;
            snprintf(nb.data(), sizeof(nb), "%.*s",
                     CC_IDENTIFIER(r->typedef_name));
            common::buffer_string_append(&b, nb.data());
        } else {
            *ok = false;
        }
        break;
    }
    default: {
        const char *n = cc::type_integer_name(x->kind);

        if (cc::type_kind_is_integer(x->kind) && x->n &&
            !(x->flags & cc::AST_TYPE_FLAG_ATOMIC)) {
            std::array<char, 64> bn;

            snprintf(bn.data(), sizeof(bn), "%s_BitInt(%u)",
                     cc::type_is_signed(c, t) ? "" : "unsigned ", x->n);
            common::buffer_string_append(&b, bn.data());
            break;
        }

        if (!n)
            *ok = false;
        else
            common::buffer_string_append(&b, n);
    }
    }
    if (inner[0]) {
        if (inner[0] != '[') /* clang: 'int[2]', 'int (*)[2]' */
            common::buffer_string_append(&b, " ");
        common::buffer_string_append(&b, inner);
    }
    common::buffer_append(out, b.p, b.n);
}

/* the next of the TU's 8 type-name buffers (per TU: vccd compiles on many threads) */
struct TypeName {
    common::Buffer buffer;
    char bytes[4096];
};

static common::Buffer *type_name_buffer(cc::Context *c)
{
    cc::TypeName *s;

    if (!c->tyb &&
        !(c->tyb = static_cast<cc::TypeName *>(malloc(8 * sizeof(*c->tyb)))))
        [[unlikely]]
        common::out_of_memory();
    s = &c->tyb[c->tyk++ & 7];
    common::buffer_fixed(&s->buffer, s->bytes, sizeof(s->bytes));
    return &s->buffer;
}

/* t as clang spells it in diagnostics (buffers in rotation: tybuf) */
CC_PRIVATE const char *tyname(cc::Context *c, cc::ast_qualified_type t)
{
    bool ok = true;
    common::Buffer *o = cc::type_name_buffer(c);

    cc::type_spell(c, t, "", o, &ok);
    return o->p;
}

const char *type_diagnostic_name(cc::Context *c, cc::ast_qualified_type t)
{
    return cc::tyname(c, t);
}

} // namespace cc
