/* vcc front end: overloadable: Itanium mangling as clang does it for C */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/literal.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* ---------------- overloadable: Itanium mangling as clang does it for C ---------------- */

/* the writer of the C++ front end's mangler (frontend/itanium/writer.h),
   with the substitution candidates of a C function's parameter types:
   canonical (qualified) types, in order ([abi:mangling-compression]) */
struct Mangler {
    itanium::Writer out;
    std::array<cc::AstQualifiedType, 64> sub{};
    uint32_t nsub = 0;

    explicit Mangler(common::Buffer *b) : out(b)
    {
    }
};

static void mangle_source_name(cc::Mangler *m, uint32_t id)
{
    int l = 0;
    const char *s = cc::identifier_name(id, &l);

    m->out.source_name(s, static_cast<size_t>(l));
}

/* <substitution> for a type seen before; false if t is new */
static bool mangle_substitution_find(cc::Mangler *m, cc::AstQualifiedType t)
{
    for (uint32_t i = 0; i < m->nsub; i++)
        if (m->sub[i] == t) {
            m->out.substitution(i);
            return true;
        }
    return false;
}

static void mangle_substitution_add(cc::Mangler *m, cc::AstQualifiedType t)
{
    if (m->nsub < 64)
        m->sub[m->nsub++] = t;
}

/* [abi:mangling-builtin]'s row of a basic type; none for another */
static itanium::Builtin mangle_builtin(int k)
{
    switch (k) {
    case cc::AstTypeVoid:
        return itanium::Builtin::Void;
    case cc::AstTypeBool:
        return itanium::Builtin::Bool;
    case cc::AstTypeChar:
        return itanium::Builtin::Char;
    case cc::AstTypeSignedChar:
        return itanium::Builtin::SignedChar;
    case cc::AstTypeUnsignedChar:
        return itanium::Builtin::UnsignedChar;
    case cc::AstTypeShort:
        return itanium::Builtin::ShortInt;
    case cc::AstTypeUnsignedShort:
        return itanium::Builtin::UnsignedShortInt;
    case cc::AstTypeInt:
        return itanium::Builtin::Int;
    case cc::AstTypeUnsignedInt:
        return itanium::Builtin::UnsignedInt;
    case cc::AstTypeLong:
        return itanium::Builtin::LongInt;
    case cc::AstTypeUnsignedLong:
        return itanium::Builtin::UnsignedLongInt;
    case cc::AstTypeLongLong:
        return itanium::Builtin::LongLongInt;
    case cc::AstTypeUnsignedLongLong:
        return itanium::Builtin::UnsignedLongLongInt;
    case cc::AstTypeInt128:
        return itanium::Builtin::Int128;
    case cc::AstTypeUint128:
        return itanium::Builtin::UnsignedInt128;
    case cc::AstTypeBfloat16:
        return itanium::Builtin::Bfloat16;
    case cc::AstTypeFloat16:
        return itanium::Builtin::Float16;
    case cc::AstTypeFloat:
        return itanium::Builtin::Float;
    case cc::AstTypeDouble:
        return itanium::Builtin::Double;
    case cc::AstTypeLongDouble:
        return itanium::Builtin::LongDouble;
    case cc::AstTypeFloat128:
        return itanium::Builtin::Float128;
    default:
        return itanium::Builtin::None;
    }
}

/* [abi:mangling-type] of a C type */
static void mangle_type(cc::Context *c, cc::Mangler *m, cc::AstQualifiedType t)
{
    using itanium::Terminal;
    int q = cc::ast_type_qualifiers(t), k = 0;
    const cc::Ctype *x = nullptr;

    t = cc::canon(c, t); /* keeps the qualifiers */
    k = cc::type_kind(c, t);
    if (!q && k < cc::AstTypePointer) {
        m->out.write(cc::mangle_builtin(k));
        return;
    }
    if (cc::mangle_substitution_find(m, t))
        return;
    if (q) {
        /* <qualified-type>, <CV-qualifiers> ::= [r] [V] [K] */
        if (q & cc::AstQualifierRestrict)
            m->out.write(Terminal::RRestrictQualifier);
        if (q & cc::AstQualifierVolatile)
            m->out.write(Terminal::VVolatileQualifier);
        if (q & cc::AstQualifierConst)
            m->out.write(Terminal::KConstQualifier);
        cc::mangle_type(c, m, cc::ast_type_unqualified(t));
        cc::mangle_substitution_add(m, t);
        return;
    }
    x = cc::type_at(c, t);
    switch (k) {
    case cc::AstTypePointer:
        m->out.write(Terminal::PPointer);
        cc::mangle_type(c, m, x->base);
        break;
    case cc::AstTypeArray:
        m->out.write(Terminal::AArrayType);
        if (!(x->flags & (cc::AstTypeFlagIncomplete | cc::AstTypeFlagVla)))
            m->out.number(x->n);
        m->out.write(Terminal::Underscore);
        cc::mangle_type(c, m, x->base);
        break;
    case cc::AstTypeFunction:
        m->out.write(Terminal::FFunctionType);
        cc::mangle_type(c, m, x->base);
        if (!x->n && !(x->flags & cc::AstTypeFlagVariadic))
            m->out.write(itanium::Builtin::Void);
        for (uint32_t i = 0; i < x->n; i++)
            cc::mangle_type(
                c, m, cc::ast_type_unqualified(c->types.params[x->aux + i]));
        if (x->flags & cc::AstTypeFlagVariadic)
            m->out.write(Terminal::ZEllipsis);
        m->out.write(Terminal::EEnd);
        break;
    default: { /* struct, union, enum */
        const cc::Tag *r = &c->types.tags[x->aux];
        uint32_t id = 0;
        if (r->name) {
            id = r->name;
        } else {
            id = r->typedef_name;
        }

        if (id) {
            cc::mangle_source_name(m, id);
        } else {
            m->out.write(Terminal::UtUnnamedType);
            m->out.write(Terminal::Underscore);
        }
        break;
    }
    }
    cc::mangle_substitution_add(m, t);
}

/* _Z[L]<name><params> as clang mangles an overloadable C function; 0 if it does not fit */
static uint32_t mangle_overload(cc::Context *c, uint32_t s)
{
    using itanium::Terminal;
    const cc::Sym *y = &c->syms[s];
    const cc::Ctype *f = cc::type_at(c, y->ty);
    std::array<char, 512> storage;
    common::Buffer b{};
    uint32_t si = 0;
    char *keep = nullptr;

    common::buffer_fixed(&b, storage.data(), sizeof(storage));
    b.flags |= common::VbufferSticky;
    cc::Mangler m(&b);
    m.out.write(Terminal::UnderscoreZMangledName);
    if (y->sc == cc::AstStorageStatic)
        m.out.write(Terminal::LInternalLinkage);
    cc::mangle_source_name(&m, y->name);
    if (!f->n && !(f->flags & cc::AstTypeFlagVariadic))
        m.out.write(itanium::Builtin::Void);
    for (uint32_t i = 0; i < f->n; i++)
        cc::mangle_type(c, &m,
                        cc::ast_type_unqualified(c->types.params[f->aux + i]));
    if (f->flags & cc::AstTypeFlagVariadic)
        m.out.write(Terminal::ZEllipsis);
    if (b.failed)
        return 0;
    keep = static_cast<char *>(cc::heap_allocate(c, b.n + 1));
    memcpy(keep, b.p, b.n);
    keep[b.n] = 0;
    si = c->nstr++;
    c->strs[si] =
        VCC_LITERAL(Cstr, keep, (uint32_t)b.n + 1, 1, lex::LexTokenString);
    return si + 1;
}

/* give an overloadable function its mangled name (unless it has an asm label) */
void mangle_overload_name_set(cc::Context *c, uint32_t s)
{
    cc::Sym *y = &c->syms[s];
    Attrs a{};

    if (y->attrs && c->attr[y->attrs].asmname)
        return;
    memset(&a, 0, sizeof(a));
    a.asmname = cc::mangle_overload(c, s);
    if (a.asmname)
        cc::attribute_apply_symbol(c, y, &a);
}

} // namespace cc

} // extern "C++"
