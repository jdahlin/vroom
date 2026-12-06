/* vcc front end: overloadable: Itanium mangling as clang does it for C */
#include <array>
#include "common/literal.h"
#include "cc-internal.h"
#include "frontend/itanium/writer.h"

namespace cc
{

/* ---------------- overloadable: Itanium mangling as clang does it for C ---------------- */

/* the writer of the C++ front end's mangler (frontend/itanium/writer.h),
   with the substitution candidates of a C function's parameter types:
   canonical (qualified) types, in order ([abi:mangling-compression]) */
struct Mangler {
    itanium::Writer out;
    std::array<cc::AstQualifiedType, 64> sub;
    uint32_t nsub = 0;

    explicit Mangler(common::Buffer *b) : out(b)
    {
    }
};

static void mangle_source_name(cc::Mangler *m, uint32_t id)
{
    int l;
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
        return itanium::Builtin::void_;
    case cc::AstTypeBool:
        return itanium::Builtin::bool_;
    case cc::AstTypeChar:
        return itanium::Builtin::char_;
    case cc::AstTypeSignedChar:
        return itanium::Builtin::signed_char;
    case cc::AstTypeUnsignedChar:
        return itanium::Builtin::unsigned_char;
    case cc::AstTypeShort:
        return itanium::Builtin::short_int;
    case cc::AstTypeUnsignedShort:
        return itanium::Builtin::unsigned_short_int;
    case cc::AstTypeInt:
        return itanium::Builtin::int_;
    case cc::AstTypeUnsignedInt:
        return itanium::Builtin::unsigned_int;
    case cc::AstTypeLong:
        return itanium::Builtin::long_int;
    case cc::AstTypeUnsignedLong:
        return itanium::Builtin::unsigned_long_int;
    case cc::AstTypeLongLong:
        return itanium::Builtin::long_long_int;
    case cc::AstTypeUnsignedLongLong:
        return itanium::Builtin::unsigned_long_long_int;
    case cc::AstTypeInt128:
        return itanium::Builtin::int128;
    case cc::AstTypeUint128:
        return itanium::Builtin::unsigned_int128;
    case cc::AstTypeBfloat16:
        return itanium::Builtin::bfloat16;
    case cc::AstTypeFloat16:
        return itanium::Builtin::float16;
    case cc::AstTypeFloat:
        return itanium::Builtin::float_;
    case cc::AstTypeDouble:
        return itanium::Builtin::double_;
    case cc::AstTypeLongDouble:
        return itanium::Builtin::long_double;
    case cc::AstTypeFloat128:
        return itanium::Builtin::float128;
    default:
        return itanium::Builtin::none;
    }
}

/* [abi:mangling-type] of a C type */
static void mangle_type(cc::Context *c, cc::Mangler *m, cc::AstQualifiedType t)
{
    using itanium::Terminal;
    int q = AST_QUALIFIED_TYPE_QUALIFIERS(t), k;
    const cc::Ctype *x;

    t = cc::canon(c, t); /* keeps the qualifiers */
    k = AST_TYPE_KIND(c, t);
    if (!q && k < cc::AstTypePointer) {
        m->out.write(cc::mangle_builtin(k));
        return;
    }
    if (cc::mangle_substitution_find(m, t))
        return;
    if (q) {
        /* <qualified-type>, <CV-qualifiers> ::= [r] [V] [K] */
        if (q & cc::AstQualifierRestrict)
            m->out.write(Terminal::r_restrict_qualifier);
        if (q & cc::AstQualifierVolatile)
            m->out.write(Terminal::V_volatile_qualifier);
        if (q & cc::AstQualifierConst)
            m->out.write(Terminal::K_const_qualifier);
        cc::mangle_type(c, m, AST_QUALIFIED_TYPE_UNQUALIFIED(t));
        cc::mangle_substitution_add(m, t);
        return;
    }
    x = AST_TYPE(c, t);
    switch (k) {
    case cc::AstTypePointer:
        m->out.write(Terminal::P_pointer);
        cc::mangle_type(c, m, x->base);
        break;
    case cc::AstTypeArray:
        m->out.write(Terminal::A_array_type);
        if (!(x->flags & (cc::AstTypeFlagIncomplete | cc::AstTypeFlagVla)))
            m->out.number(x->n);
        m->out.write(Terminal::underscore);
        cc::mangle_type(c, m, x->base);
        break;
    case cc::AstTypeFunction:
        m->out.write(Terminal::F_function_type);
        cc::mangle_type(c, m, x->base);
        if (!x->n && !(x->flags & cc::AstTypeFlagVariadic))
            m->out.write(itanium::Builtin::void_);
        for (uint32_t i = 0; i < x->n; i++)
            cc::mangle_type(
                c, m, AST_QUALIFIED_TYPE_UNQUALIFIED(c->params[x->aux + i]));
        if (x->flags & cc::AstTypeFlagVariadic)
            m->out.write(Terminal::z_ellipsis);
        m->out.write(Terminal::E_end);
        break;
    default: { /* struct, union, enum */
        const cc::Tag *r = &c->tags[x->aux];
        uint32_t id;
        if (r->name) {
            id = r->name;
        } else {
            id = r->typedef_name;
        }

        if (id) {
            cc::mangle_source_name(m, id);
        } else {
            m->out.write(Terminal::Ut_unnamed_type);
            m->out.write(Terminal::underscore);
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
    const cc::Ctype *f = AST_TYPE(c, y->ty);
    std::array<char, 512> storage;
    common::Buffer b;
    uint32_t si;
    char *keep;

    common::buffer_fixed(&b, storage.data(), sizeof(storage));
    b.flags |= common::VbufferSticky;
    cc::Mangler m(&b);
    m.out.write(Terminal::underscore_Z_mangled_name);
    if (y->sc == cc::AstStorageStatic)
        m.out.write(Terminal::L_internal_linkage);
    cc::mangle_source_name(&m, y->name);
    if (!f->n && !(f->flags & cc::AstTypeFlagVariadic))
        m.out.write(itanium::Builtin::void_);
    for (uint32_t i = 0; i < f->n; i++)
        cc::mangle_type(c, &m,
                        AST_QUALIFIED_TYPE_UNQUALIFIED(c->params[f->aux + i]));
    if (f->flags & cc::AstTypeFlagVariadic)
        m.out.write(Terminal::z_ellipsis);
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
CC_PRIVATE void mangle_overload_name_set(cc::Context *c, uint32_t s)
{
    cc::Sym *y = &c->syms[s];
    Attrs a;

    if (y->attrs && c->attr[y->attrs].asmname)
        return;
    memset(&a, 0, sizeof(a));
    a.asmname = cc::mangle_overload(c, s);
    if (a.asmname)
        cc::attribute_apply_symbol(c, y, &a);
}

} // namespace cc
