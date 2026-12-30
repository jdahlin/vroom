/* vcc front end: types spelled as clang does in diagnostics, and as C for the layout checks */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

module cc;

import :internal;

extern "C++" {

namespace cc
{

const char *type_integer_name(int k)
{
    switch (k) {
    case cc::AstTypeBool:
        return "_Bool";
    case cc::AstTypeChar:
        return "char";
    case cc::AstTypeSignedChar:
        return "signed char";
    case cc::AstTypeUnsignedChar:
        return "unsigned char";
    case cc::AstTypeShort:
        return "short";
    case cc::AstTypeUnsignedShort:
        return "unsigned short";
    case cc::AstTypeInt:
        return "int";
    case cc::AstTypeUnsignedInt:
        return "unsigned int";
    case cc::AstTypeLong:
        return "long";
    case cc::AstTypeUnsignedLong:
        return "unsigned long";
    case cc::AstTypeLongLong:
        return "long long";
    case cc::AstTypeUnsignedLongLong:
        return "unsigned long long";
    case cc::AstTypeInt128:
        return "__int128";
    case cc::AstTypeUint128:
        return "unsigned __int128";
    default:
        return nullptr;
    }
}

/* C spelling of a type for the checks (*ok = false if it cannot be named) */
/* a type spelling: 4096 bytes on the stack; a longer one fails the job */
#define SPELLING(name)                                                         \
    char name##_bytes[4096];                                                   \
    common::Buffer name{};                                                     \
    common::buffer_fixed(&name, name##_bytes, sizeof(name##_bytes))

static void type_qualifiers_spell(common::Buffer *b, int q)
{
    if (q & cc::AstQualifierConst)
        common::buffer_string_append(b, "const ");
    if (q & cc::AstQualifierVolatile)
        common::buffer_string_append(b, "volatile ");
    if (q & cc::AstQualifierRestrict)
        common::buffer_string_append(b, "restrict ");
}

/* out = spelling of t around the declarator text inner */
void type_spell(cc::Context *c, cc::AstQualifiedType t, const char *inner,
                common::Buffer *out, bool *ok)
{
    const cc::Ctype *x = cc::type_at(c, t);
    SPELLING(b);

    if (port::
            stack_guard_low()) /* int ******...*x spells one pointer per frame */
        cc::report_fatal(c, cc::tok(c)->loc, "type nested too deeply");
    if (x->kind == cc::AstTypeArray && c->valist_tag &&
        cc::type_at(c, c->t_valist)->canon == x->canon) {
        /* x86-64's __va_list_tag[1] is spelled by its typedef, the struct as itself */
        cc::type_qualifiers_spell(&b, cc::ast_type_qualifiers(t));
        common::buffer_string_append(&b, "__builtin_va_list");
        if (inner[0]) {
            common::buffer_string_append(&b, " ");
            common::buffer_string_append(&b, inner);
        }
        common::buffer_append(out, b.p, b.n);
        return;
    }
    switch (x->kind) {
    case cc::AstTypeSveBuiltin:
        cc::type_qualifiers_spell(&b, cc::ast_type_qualifiers(t));
        common::buffer_append(
            &b, cc::identifier_string(x->aux),
            static_cast<size_t>(cc::identifier_length(x->aux)));
        if (inner[0]) {
            common::buffer_string_append(&b, " ");
            common::buffer_string_append(&b, inner);
        }
        common::buffer_append(out, b.p, b.n);
        return;
    case cc::AstTypePointer: {
        SPELLING(in);
        const cc::Ctype *bt = cc::type_at(c, x->base);
        /* __builtin_va_list * (x86-64: an array spelled by its typedef) */
        bool wrap = (bt->kind == cc::AstTypeArray &&
                     !(c->valist_tag &&
                       cc::type_at(c, c->t_valist)->canon == bt->canon)) ||
                    bt->kind == cc::AstTypeFunction;

        if (wrap)
            common::buffer_string_append(
                &in, x->flags & cc::AstTypeFlagBlock ? "(^" : "(*");
        else
            common::buffer_string_append(
                &in, x->flags & cc::AstTypeFlagBlock ? "^" : "*");
        if (cc::ast_type_qualifiers(
                t)) { /* clang: "int *const", "int *const *", "int *const p" */
            cc::type_qualifiers_spell(&in, cc::ast_type_qualifiers(t));
            if (!inner[0] && in.n && in.p[in.n - 1] == ' ')
                in.p[--in.n] = 0;
        }
        common::buffer_string_append(&in, inner);
        if (wrap)
            common::buffer_string_append(&in, ")");
        cc::type_spell(c, x->base, in.p, out, ok);
        return;
    }
    case cc::AstTypeArray: {
        SPELLING(in);
        std::array<char, 32> n;

        common::buffer_string_append(&in, inner);
        if (x->flags & (cc::AstTypeFlagIncomplete | cc::AstTypeFlagVla))
            common::buffer_string_append(&in, "[]");
        else {
            snprintf(
                n.data(), sizeof(n), "[%llu]",
                static_cast<unsigned long long>(cc::type_array_length(c, t)));
            common::buffer_string_append(&in, n.data());
        }
        cc::type_spell(c,
                       cc::ast_qualified_type(cc::ast_type_index(x->base),
                                              cc::ast_type_qualifiers(x->base) |
                                                  cc::ast_type_qualifiers(t)),
                       in.p, out, ok);
        return;
    }
    case cc::AstTypeFunction: {
        SPELLING(in);

        common::buffer_string_append(&in, inner);
        common::buffer_string_append(&in, "(");
        if (x->flags & cc::AstTypeFlagNoPrototype) {
        } else if (!x->n && !(x->flags & cc::AstTypeFlagVariadic)) {
            common::buffer_string_append(&in, "void");
        } else {
            for (uint32_t i = 0; i < x->n; i++) {
                SPELLING(p);

                if (i)
                    common::buffer_string_append(&in, ", ");
                cc::type_spell(c, c->types.params[x->aux + i], "", &p, ok);
                common::buffer_append(&in, p.p, p.n);
            }
            if (x->flags & cc::AstTypeFlagVariadic)
                common::buffer_string_append(&in, ", ...");
        }
        common::buffer_string_append(&in, ")");
        if (x->ext) /* x86-64: the other calling convention, as clang prints it */
            common::buffer_string_append(
                &in, x->ext == cc::CcFnabiMs ? " __attribute__((ms_abi))"
                                             : " __attribute__((sysv_abi))");
        x = cc::type_at(c, t);
        cc::type_spell(c, x->base, in.p, out, ok);
        return;
    }
    case cc::AstTypeVector: {
        /* clang without the typedef: __attribute__((__vector_size__(4 * sizeof(int)))) int */
        SPELLING(el);
        std::array<char, 96> n;
        uint32_t td = 0;

        cc::type_spell(c, x->base, "", &el, ok);
        /* clang keeps the typedef name (vcc: the first typedef of this vector type) */
        for (uint32_t i = 1; i < c->nsym && !td; i++)
            if (c->syms[i].kind == cc::AstSymbolTypedef && c->syms[i].name &&
                cc::ast_type_index(c->syms[i].ty) == cc::ast_type_index(t) &&
                !cc::ast_type_qualifiers(c->syms[i].ty))
                td = i;
        cc::type_qualifiers_spell(&b, cc::ast_type_qualifiers(t));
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
    cc::type_qualifiers_spell(&b, cc::ast_type_qualifiers(t));
    switch (x->kind) {
    case cc::AstTypeVoid:
        common::buffer_string_append(&b, "void");
        break;
    case cc::AstTypeBfloat16:
        common::buffer_string_append(&b, "__bf16");
        break;
    case cc::AstTypeFloat16:
        common::buffer_string_append(&b, "_Float16");
        break;
    case cc::AstTypeFloat:
        common::buffer_string_append(&b, "float");
        break;
    case cc::AstTypeDouble:
        common::buffer_string_append(&b, "double");
        break;
    case cc::AstTypeLongDouble:
        common::buffer_string_append(&b, "long double");
        break;
    case cc::AstTypeFloat128:
        common::buffer_string_append(&b, "__float128");
        break;
    case cc::AstTypeStruct:
    case cc::AstTypeUnion:
    case cc::AstTypeEnum: {
        const cc::Tag *r = &c->types.tags[x->aux];
        std::array<char, 256> nb;

        if (x->aux == c->valist_tag && c->valist_tag) {
            common::buffer_string_append(&b, cc::type_kind(c, c->t_valist) ==
                                                     cc::AstTypeArray
                                                 ? "struct __va_list_tag"
                                                 : "__builtin_va_list");
        } else if (r->name) {
            uint32_t s = cc::tag_lookup(c, r->name);

            if (!s || static_cast<uint32_t>(c->syms[s].val) != x->aux)
                *ok = false;
            snprintf(nb.data(), sizeof(nb), "%s %.*s",
                     x->kind == cc::AstTypeStruct  ? "struct"
                     : x->kind == cc::AstTypeUnion ? "union"
                                                   : "enum",
                     cc::identifier_length(r->name),
                     cc::identifier_string(r->name));
            common::buffer_string_append(&b, nb.data());
        } else if (r->typedef_name) {
            uint32_t s = cc::symbol_lookup(c, r->typedef_name);

            if (!s || c->syms[s].kind != cc::AstSymbolTypedef ||
                cc::type_at(c, c->syms[s].ty)->canon !=
                    cc::type_at(c, t)->canon)
                *ok = false;
            snprintf(nb.data(), sizeof(nb), "%.*s",
                     cc::identifier_length(r->typedef_name),
                     cc::identifier_string(r->typedef_name));
            common::buffer_string_append(&b, nb.data());
        } else {
            *ok = false;
        }
        break;
    }
    default: {
        const char *n = cc::type_integer_name(x->kind);

        if (cc::type_kind_is_integer(x->kind) && x->n &&
            !(x->flags & cc::AstTypeFlagAtomic)) {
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

/* the next of the TU's 8 type-name buffers (per TU) */
struct TypeName {
    common::Buffer buffer;
    char bytes[4096];
};

static common::Buffer *type_name_buffer(cc::Context *c)
{
    cc::TypeName *s = nullptr;

    if (!c->tyb &&
        !(c->tyb = static_cast<cc::TypeName *>(malloc(8 * sizeof(*c->tyb)))))
        [[unlikely]]
        common::out_of_memory();
    s = &c->tyb[c->tyk++ & 7];
    common::buffer_fixed(&s->buffer, s->bytes, sizeof(s->bytes));
    return &s->buffer;
}

/* t as clang spells it in diagnostics (buffers in rotation: tybuf) */
const char *tyname(cc::Context *c, cc::AstQualifiedType t)
{
    bool ok = true;
    common::Buffer *o = cc::type_name_buffer(c);

    cc::type_spell(c, t, "", o, &ok);
    return o->p;
}

const char *type_diagnostic_name(cc::Unit *unit, cc::AstQualifiedType t)
{
    cc::Context *c = cc::context_of(unit);
    return cc::tyname(c, t);
}

} // namespace cc

} // extern "C++"
