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
    std::array<AstQualifiedType, 64> sub{};
    uint32_t nsub = 0;

    explicit Mangler(common::Buffer *b) : out(b)
    {
    }
};

static void mangle_source_name(Mangler *m, uint32_t id)
{
    int l = 0;
    const char *s = identifier_name(id, &l);

    m->out.source_name(s, static_cast<size_t>(l));
}

/* <substitution> for a type seen before; false if t is new */
static bool mangle_substitution_find(Mangler *m, AstQualifiedType t)
{
    for (uint32_t i = 0; i < m->nsub; i++)
        if (m->sub[i] == t) {
            m->out.substitution(i);
            return true;
        }
    return false;
}

static void mangle_substitution_add(Mangler *m, AstQualifiedType t)
{
    if (m->nsub < 64)
        m->sub[m->nsub++] = t;
}

/* [abi:mangling-builtin]'s row of a basic type; none for another */
static itanium::Builtin mangle_builtin(int k)
{
    switch (k) {
    case AstTypeVoid:
        return itanium::Builtin::Void;
    case AstTypeBool:
        return itanium::Builtin::Bool;
    case AstTypeChar:
        return itanium::Builtin::Char;
    case AstTypeSignedChar:
        return itanium::Builtin::SignedChar;
    case AstTypeUnsignedChar:
        return itanium::Builtin::UnsignedChar;
    case AstTypeShort:
        return itanium::Builtin::ShortInt;
    case AstTypeUnsignedShort:
        return itanium::Builtin::UnsignedShortInt;
    case AstTypeInt:
        return itanium::Builtin::Int;
    case AstTypeUnsignedInt:
        return itanium::Builtin::UnsignedInt;
    case AstTypeLong:
        return itanium::Builtin::LongInt;
    case AstTypeUnsignedLong:
        return itanium::Builtin::UnsignedLongInt;
    case AstTypeLongLong:
        return itanium::Builtin::LongLongInt;
    case AstTypeUnsignedLongLong:
        return itanium::Builtin::UnsignedLongLongInt;
    case AstTypeInt128:
        return itanium::Builtin::Int128;
    case AstTypeUint128:
        return itanium::Builtin::UnsignedInt128;
    case AstTypeBfloat16:
        return itanium::Builtin::Bfloat16;
    case AstTypeFloat16:
        return itanium::Builtin::Float16;
    case AstTypeFloat:
        return itanium::Builtin::Float;
    case AstTypeDouble:
        return itanium::Builtin::Double;
    case AstTypeLongDouble:
        return itanium::Builtin::LongDouble;
    case AstTypeFloat128:
        return itanium::Builtin::Float128;
    default:
        return itanium::Builtin::None;
    }
}

/* [abi:mangling-type] of a C type */
static void mangle_type(Context *c, Mangler *m, AstQualifiedType t)
{
    using itanium::Terminal;
    int q = ast_type_qualifiers(t), k = 0;
    const Ctype *x = nullptr;

    t = canon(c, t); /* keeps the qualifiers */
    k = type_kind(c, t);
    if (!q && k < AstTypePointer) {
        m->out.write(mangle_builtin(k));
        return;
    }
    if (mangle_substitution_find(m, t))
        return;
    if (q) {
        /* <qualified-type>, <CV-qualifiers> ::= [r] [V] [K] */
        if (q & AstQualifierRestrict)
            m->out.write(Terminal::RRestrictQualifier);
        if (q & AstQualifierVolatile)
            m->out.write(Terminal::VVolatileQualifier);
        if (q & AstQualifierConst)
            m->out.write(Terminal::KConstQualifier);
        mangle_type(c, m, ast_type_unqualified(t));
        mangle_substitution_add(m, t);
        return;
    }
    x = type_at(c, t);
    switch (k) {
    case AstTypePointer:
        m->out.write(Terminal::PPointer);
        mangle_type(c, m, x->base);
        break;
    case AstTypeArray:
        m->out.write(Terminal::AArrayType);
        if (!(x->flags & (AstTypeFlagIncomplete | AstTypeFlagVla)))
            m->out.number(x->n);
        m->out.write(Terminal::Underscore);
        mangle_type(c, m, x->base);
        break;
    case AstTypeFunction:
        m->out.write(Terminal::FFunctionType);
        mangle_type(c, m, x->base);
        if (!x->n && !(x->flags & AstTypeFlagVariadic))
            m->out.write(itanium::Builtin::Void);
        for (uint32_t i = 0; i < x->n; i++)
            mangle_type(c, m,
                        ast_type_unqualified(c->types.params[x->aux + i]));
        if (x->flags & AstTypeFlagVariadic)
            m->out.write(Terminal::ZEllipsis);
        m->out.write(Terminal::EEnd);
        break;
    default: { /* struct, union, enum */
        const Tag *r = &c->types.tags[x->aux];
        uint32_t id = 0;
        if (r->name) {
            id = r->name;
        } else {
            id = r->typedef_name;
        }

        if (id) {
            mangle_source_name(m, id);
        } else {
            m->out.write(Terminal::UtUnnamedType);
            m->out.write(Terminal::Underscore);
        }
        break;
    }
    }
    mangle_substitution_add(m, t);
}

/* _Z[L]<name><params> as clang mangles an overloadable C function; 0 if it does not fit */
static uint32_t mangle_overload(Context *c, uint32_t s)
{
    using itanium::Terminal;
    const Sym *y = &c->syms[s];
    const Ctype *f = type_at(c, y->ty);
    std::array<char, 512> storage;
    common::Buffer b{};
    uint32_t si = 0;
    char *keep = nullptr;

    common::buffer_fixed(&b, storage.data(), sizeof(storage));
    b.flags |= common::VbufferSticky;
    Mangler m(&b);
    m.out.write(Terminal::UnderscoreZMangledName);
    if (y->sc == AstStorageStatic)
        m.out.write(Terminal::LInternalLinkage);
    mangle_source_name(&m, y->name);
    if (!f->n && !(f->flags & AstTypeFlagVariadic))
        m.out.write(itanium::Builtin::Void);
    for (uint32_t i = 0; i < f->n; i++)
        mangle_type(c, &m, ast_type_unqualified(c->types.params[f->aux + i]));
    if (f->flags & AstTypeFlagVariadic)
        m.out.write(Terminal::ZEllipsis);
    if (b.failed)
        return 0;
    keep = static_cast<char *>(heap_allocate(c, b.n + 1));
    memcpy(keep, b.p, b.n);
    keep[b.n] = 0;
    si = c->nstr++;
    c->strs[si] =
        VCC_LITERAL(Cstr, keep, (uint32_t)b.n + 1, 1, lex::LexTokenString);
    return si + 1;
}

/* give an overloadable function its mangled name (unless it has an asm label) */
void mangle_overload_name_set(Context *c, uint32_t s)
{
    Sym *y = &c->syms[s];
    Attrs a{};

    if (y->attrs && c->attr[y->attrs].asmname)
        return;
    memset(&a, 0, sizeof(a));
    a.asmname = mangle_overload(c, s);
    if (a.asmname)
        attribute_apply_symbol(c, y, &a);
}

} // namespace cc

} // extern "C++"
