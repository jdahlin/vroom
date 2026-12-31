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

const char *type_integer_name(AstTypeKind k)
{
    switch (k) {
    case AstTypeKind::Bool:
        return "_Bool";
    case AstTypeKind::Char:
        return "char";
    case AstTypeKind::SignedChar:
        return "signed char";
    case AstTypeKind::UnsignedChar:
        return "unsigned char";
    case AstTypeKind::Short:
        return "short";
    case AstTypeKind::UnsignedShort:
        return "unsigned short";
    case AstTypeKind::Int:
        return "int";
    case AstTypeKind::UnsignedInt:
        return "unsigned int";
    case AstTypeKind::Long:
        return "long";
    case AstTypeKind::UnsignedLong:
        return "unsigned long";
    case AstTypeKind::LongLong:
        return "long long";
    case AstTypeKind::UnsignedLongLong:
        return "unsigned long long";
    case AstTypeKind::Int128:
        return "__int128";
    case AstTypeKind::Uint128:
        return "unsigned __int128";
    default:
        return {};
    }
}

/* C spelling of a type for the checks (*ok = false if it cannot be named) */
/* a type spelling: 4096 bytes on the stack; a longer one fails the job */
using SpellingBytes = std::array<char, 4096>;
static common::Buffer spelling_buffer(SpellingBytes &bytes)
{
    common::Buffer b{};
    common::buffer_fixed(&b, bytes.data(), bytes.size());
    return b;
}

static void type_qualifiers_spell(common::Buffer *b, int q)
{
    if (q & AstQualifierConst)
        common::buffer_string_append(b, "const ");
    if (q & AstQualifierVolatile)
        common::buffer_string_append(b, "volatile ");
    if (q & AstQualifierRestrict)
        common::buffer_string_append(b, "restrict ");
}

/* out = spelling of t around the declarator text inner */
void type_spell(Context *c, AstQualifiedType t, const char *inner,
                common::Buffer *out, bool *ok)
{
    const Ctype *x = type_at(c, t);
    SpellingBytes b_bytes;
    common::Buffer b = spelling_buffer(b_bytes);

    if (port::
            stack_guard_low()) /* int ******...*x spells one pointer per frame */
        report_fatal(c, tok(c)->loc, "type nested too deeply");
    if (x->flags & AstTypeFlagAtomic) {
        type_qualifiers_spell(&b, ast_type_qualifiers(t));
        common::buffer_string_append(&b, "_Atomic(");
        type_spell(c, ast_type_unqualified(type_unatomic(c, t)), "", &b, ok);
        common::buffer_string_append(&b, ")");
        if (inner[0]) {
            common::buffer_string_append(&b, " ");
            common::buffer_string_append(&b, inner);
        }
        common::buffer_append(out, b.p, b.n);
        return;
    }
    if (x->kind == AstTypeKind::Array && c->valist_tag &&
        type_at(c, c->t_valist)->canon == x->canon) {
        /* x86-64's __va_list_tag[1] is spelled by its typedef, the struct as itself */
        type_qualifiers_spell(&b, ast_type_qualifiers(t));
        common::buffer_string_append(&b, "__builtin_va_list");
        if (inner[0]) {
            common::buffer_string_append(&b, " ");
            common::buffer_string_append(&b, inner);
        }
        common::buffer_append(out, b.p, b.n);
        return;
    }
    switch (x->kind) {
    case AstTypeKind::SveBuiltin:
        type_qualifiers_spell(&b, ast_type_qualifiers(t));
        common::buffer_append(&b, identifier_string(x->aux),
                              static_cast<size_t>(identifier_length(x->aux)));
        if (inner[0]) {
            common::buffer_string_append(&b, " ");
            common::buffer_string_append(&b, inner);
        }
        common::buffer_append(out, b.p, b.n);
        return;
    case AstTypeKind::Pointer: {
        SpellingBytes in_bytes;
        common::Buffer in = spelling_buffer(in_bytes);
        const Ctype *bt = type_at(c, x->base);
        /* __builtin_va_list * (x86-64: an array spelled by its typedef) */
        bool wrap =
            (bt->kind == AstTypeKind::Array &&
             !(c->valist_tag && type_at(c, c->t_valist)->canon == bt->canon)) ||
            bt->kind == AstTypeKind::Function;

        if (wrap)
            common::buffer_string_append(
                &in, x->flags & AstTypeFlagBlock ? "(^" : "(*");
        else
            common::buffer_string_append(
                &in, x->flags & AstTypeFlagBlock ? "^" : "*");
        if (ast_type_qualifiers(
                t)) { /* clang: "int *const", "int *const *", "int *const p" */
            type_qualifiers_spell(&in, ast_type_qualifiers(t));
            if (!inner[0] && in.n && in.p[in.n - 1] == ' ')
                in.p[--in.n] = 0;
        }
        common::buffer_string_append(&in, inner);
        if (wrap)
            common::buffer_string_append(&in, ")");
        type_spell(c, x->base, in.p, out, ok);
        return;
    }
    case AstTypeKind::Array: {
        SpellingBytes in_bytes;
        common::Buffer in = spelling_buffer(in_bytes);
        std::array<char, 32> n;

        common::buffer_string_append(&in, inner);
        if (x->flags & (AstTypeFlagIncomplete | AstTypeFlagVla))
            common::buffer_string_append(&in, "[]");
        else {
            snprintf(n.data(), sizeof(n), "[%llu]",
                     static_cast<unsigned long long>(type_array_length(c, t)));
            common::buffer_string_append(&in, n.data());
        }
        type_spell(c,
                   ast_qualified_type(ast_type_index(x->base),
                                      ast_type_qualifiers(x->base) |
                                          ast_type_qualifiers(t)),
                   in.p, out, ok);
        return;
    }
    case AstTypeKind::Function: {
        SpellingBytes in_bytes;
        common::Buffer in = spelling_buffer(in_bytes);

        common::buffer_string_append(&in, inner);
        common::buffer_string_append(&in, "(");
        if (x->flags & AstTypeFlagNoPrototype) {
        } else if (!x->n && !(x->flags & AstTypeFlagVariadic)) {
            common::buffer_string_append(&in, "void");
        } else {
            for (uint32_t i = 0; i < x->n; i++) {
                SpellingBytes p_bytes;
                common::Buffer p = spelling_buffer(p_bytes);

                if (i)
                    common::buffer_string_append(&in, ", ");
                type_spell(c, c->types.params[x->aux + i], "", &p, ok);
                common::buffer_append(&in, p.p, p.n);
            }
            if (x->flags & AstTypeFlagVariadic)
                common::buffer_string_append(&in, ", ...");
        }
        common::buffer_string_append(&in, ")");
        if (x->ext) { /* the other calling convention, as clang prints it */
            common::buffer_string_append(&in, " __attribute__((");
            common::buffer_string_append(
                &in, function_abi_name(static_cast<FunctionAbi>(x->ext)));
            common::buffer_string_append(&in, "))");
        }
        x = type_at(c, t);
        type_spell(c, x->base, in.p, out, ok);
        return;
    }
    case AstTypeKind::Vector: {
        /* clang without the typedef: __attribute__((__vector_size__(4 * sizeof(int)))) int */
        SpellingBytes el_bytes;
        common::Buffer el = spelling_buffer(el_bytes);
        std::array<char, 96> n;
        uint32_t td = 0;

        type_spell(c, x->base, "", &el, ok);
        /* clang keeps the typedef name (vcc: the first typedef of this vector type) */
        for (uint32_t i = 1; i < c->nsym && !td; i++)
            if (c->syms[i].kind == AstSymbolKind::Typedef && c->syms[i].name &&
                ast_type_index(c->syms[i].ty) == ast_type_index(t) &&
                !ast_type_qualifiers(c->syms[i].ty))
                td = i;
        type_qualifiers_spell(&b, ast_type_qualifiers(t));
        if (td) {
            common::buffer_append(
                &b, identifier_string(c->syms[td].name),
                static_cast<size_t>(identifier_length(c->syms[td].name)));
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
                 static_cast<unsigned long long>(type_size(c, t) /
                                                 type_size(c, x->base)));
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
    type_qualifiers_spell(&b, ast_type_qualifiers(t));
    switch (x->kind) {
    case AstTypeKind::Void:
        common::buffer_string_append(&b, "void");
        break;
    case AstTypeKind::Bfloat16:
        common::buffer_string_append(&b, "__bf16");
        break;
    case AstTypeKind::Float16:
        common::buffer_string_append(&b, "_Float16");
        break;
    case AstTypeKind::Float:
        common::buffer_string_append(&b, "float");
        break;
    case AstTypeKind::Double:
        common::buffer_string_append(&b, "double");
        break;
    case AstTypeKind::LongDouble:
        common::buffer_string_append(&b, "long double");
        break;
    case AstTypeKind::Float128:
        common::buffer_string_append(&b, "__float128");
        break;
    case AstTypeKind::Struct:
    case AstTypeKind::Union:
    case AstTypeKind::Enum: {
        const Tag *r = &c->types.tags[x->aux];
        std::array<char, 256> nb;

        if (x->aux == c->valist_tag && c->valist_tag) {
            common::buffer_string_append(&b, type_kind(c, c->t_valist) ==
                                                     AstTypeKind::Array
                                                 ? "struct __va_list_tag"
                                                 : "__builtin_va_list");
        } else if (r->flags & AstRecordFlagComplex) {
            common::buffer_string_append(&b, "_Complex ");
            type_spell(c, complex_element_type(c, t), "", &b, ok);
        } else if (r->name) {
            uint32_t s = tag_lookup(c, r->name);

            if (!s || static_cast<uint32_t>(c->syms[s].val) != x->aux)
                *ok = false;
            snprintf(nb.data(), sizeof(nb), "%s %.*s",
                     x->kind == AstTypeKind::Struct  ? "struct"
                     : x->kind == AstTypeKind::Union ? "union"
                                                     : "enum",
                     identifier_length(r->name), identifier_string(r->name));
            common::buffer_string_append(&b, nb.data());
        } else if (r->typedef_name) {
            uint32_t s = symbol_lookup(c, r->typedef_name);

            if (!s || c->syms[s].kind != AstSymbolKind::Typedef ||
                type_at(c, c->syms[s].ty)->canon != type_at(c, t)->canon)
                *ok = false;
            snprintf(nb.data(), sizeof(nb), "%.*s",
                     identifier_length(r->typedef_name),
                     identifier_string(r->typedef_name));
            common::buffer_string_append(&b, nb.data());
        } else {
            *ok = false;
        }
        break;
    }
    default: {
        const char *n = type_integer_name(x->kind);
        if (x->kind == AstTypeKind::Bool && c->o->std == 23)
            n = "bool";

        if (type_kind_is_integer(x->kind) && x->n &&
            !(x->flags & AstTypeFlagAtomic)) {
            std::array<char, 64> bn;

            snprintf(bn.data(), sizeof(bn), "%s_BitInt(%u)",
                     type_is_signed(c, t) ? "" : "unsigned ", x->n);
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

static common::Buffer *type_name_buffer(Context *c)
{
    TypeName &s = c->tyb[c->tyk++ & 7];

    common::buffer_fixed(&s.buffer, s.bytes.data(), s.bytes.size());
    return &s.buffer;
}

/* t as clang spells it in diagnostics (buffers in rotation: tybuf) */
const char *tyname(Context *c, AstQualifiedType t)
{
    bool ok = true;
    common::Buffer *o = type_name_buffer(c);

    type_spell(c, t, "", o, &ok);
    return o->p;
}

const char *type_diagnostic_name(Unit *unit, AstQualifiedType t)
{
    Context *c = context_of(unit);
    return tyname(c, t);
}

} // namespace cc

} // extern "C++"
