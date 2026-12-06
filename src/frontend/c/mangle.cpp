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
    itanium::writer out;
    std::array<cc::ast_qualified_type, 64> sub;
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
static bool mangle_substitution_find(cc::Mangler *m, cc::ast_qualified_type t)
{
    for (uint32_t i = 0; i < m->nsub; i++)
        if (m->sub[i] == t) {
            m->out.substitution(i);
            return true;
        }
    return false;
}

static void mangle_substitution_add(cc::Mangler *m, cc::ast_qualified_type t)
{
    if (m->nsub < 64)
        m->sub[m->nsub++] = t;
}

/* [abi:mangling-builtin]'s row of a basic type; none for another */
static itanium::builtin mangle_builtin(int k)
{
    switch (k) {
    case cc::AST_TYPE_VOID:
        return itanium::builtin::void_;
    case cc::AST_TYPE_BOOL:
        return itanium::builtin::bool_;
    case cc::AST_TYPE_CHAR:
        return itanium::builtin::char_;
    case cc::AST_TYPE_SIGNED_CHAR:
        return itanium::builtin::signed_char;
    case cc::AST_TYPE_UNSIGNED_CHAR:
        return itanium::builtin::unsigned_char;
    case cc::AST_TYPE_SHORT:
        return itanium::builtin::short_int;
    case cc::AST_TYPE_UNSIGNED_SHORT:
        return itanium::builtin::unsigned_short_int;
    case cc::AST_TYPE_INT:
        return itanium::builtin::int_;
    case cc::AST_TYPE_UNSIGNED_INT:
        return itanium::builtin::unsigned_int;
    case cc::AST_TYPE_LONG:
        return itanium::builtin::long_int;
    case cc::AST_TYPE_UNSIGNED_LONG:
        return itanium::builtin::unsigned_long_int;
    case cc::AST_TYPE_LONG_LONG:
        return itanium::builtin::long_long_int;
    case cc::AST_TYPE_UNSIGNED_LONG_LONG:
        return itanium::builtin::unsigned_long_long_int;
    case cc::AST_TYPE_INT128:
        return itanium::builtin::int128;
    case cc::AST_TYPE_UINT128:
        return itanium::builtin::unsigned_int128;
    case cc::AST_TYPE_BFLOAT16:
        return itanium::builtin::bfloat16;
    case cc::AST_TYPE_FLOAT16:
        return itanium::builtin::float16;
    case cc::AST_TYPE_FLOAT:
        return itanium::builtin::float_;
    case cc::AST_TYPE_DOUBLE:
        return itanium::builtin::double_;
    case cc::AST_TYPE_LONG_DOUBLE:
        return itanium::builtin::long_double;
    case cc::AST_TYPE_FLOAT128:
        return itanium::builtin::float128;
    default:
        return itanium::builtin::none;
    }
}

/* [abi:mangling-type] of a C type */
static void mangle_type(cc::Context *c, cc::Mangler *m,
                        cc::ast_qualified_type t)
{
    using itanium::terminal;
    int q = AST_QUALIFIED_TYPE_QUALIFIERS(t), k;
    const cc::ctype *x;

    t = cc::canon(c, t); /* keeps the qualifiers */
    k = AST_TYPE_KIND(c, t);
    if (!q && k < cc::AST_TYPE_POINTER) {
        m->out.write(cc::mangle_builtin(k));
        return;
    }
    if (cc::mangle_substitution_find(m, t))
        return;
    if (q) {
        /* <qualified-type>, <CV-qualifiers> ::= [r] [V] [K] */
        if (q & cc::AST_QUALIFIER_RESTRICT)
            m->out.write(terminal::r_restrict_qualifier);
        if (q & cc::AST_QUALIFIER_VOLATILE)
            m->out.write(terminal::V_volatile_qualifier);
        if (q & cc::AST_QUALIFIER_CONST)
            m->out.write(terminal::K_const_qualifier);
        cc::mangle_type(c, m, AST_QUALIFIED_TYPE_UNQUALIFIED(t));
        cc::mangle_substitution_add(m, t);
        return;
    }
    x = AST_TYPE(c, t);
    switch (k) {
    case cc::AST_TYPE_POINTER:
        m->out.write(terminal::P_pointer);
        cc::mangle_type(c, m, x->base);
        break;
    case cc::AST_TYPE_ARRAY:
        m->out.write(terminal::A_array_type);
        if (!(x->flags &
              (cc::AST_TYPE_FLAG_INCOMPLETE | cc::AST_TYPE_FLAG_VLA)))
            m->out.number(x->n);
        m->out.write(terminal::underscore);
        cc::mangle_type(c, m, x->base);
        break;
    case cc::AST_TYPE_FUNCTION:
        m->out.write(terminal::F_function_type);
        cc::mangle_type(c, m, x->base);
        if (!x->n && !(x->flags & cc::AST_TYPE_FLAG_VARIADIC))
            m->out.write(itanium::builtin::void_);
        for (uint32_t i = 0; i < x->n; i++)
            cc::mangle_type(
                c, m, AST_QUALIFIED_TYPE_UNQUALIFIED(c->params[x->aux + i]));
        if (x->flags & cc::AST_TYPE_FLAG_VARIADIC)
            m->out.write(terminal::z_ellipsis);
        m->out.write(terminal::E_end);
        break;
    default: { /* struct, union, enum */
        const cc::tag *r = &c->tags[x->aux];
        uint32_t id;
        if (r->name) {
            id = r->name;
        } else {
            id = r->typedef_name;
        }

        if (id) {
            cc::mangle_source_name(m, id);
        } else {
            m->out.write(terminal::Ut_unnamed_type);
            m->out.write(terminal::underscore);
        }
        break;
    }
    }
    cc::mangle_substitution_add(m, t);
}

/* _Z[L]<name><params> as clang mangles an overloadable C function; 0 if it does not fit */
static uint32_t mangle_overload(cc::Context *c, uint32_t s)
{
    using itanium::terminal;
    const cc::sym *y = &c->syms[s];
    const cc::ctype *f = AST_TYPE(c, y->ty);
    std::array<char, 512> storage;
    common::Buffer b;
    uint32_t si;
    char *keep;

    common::buffer_fixed(&b, storage.data(), sizeof(storage));
    b.flags |= common::VBUFFER_STICKY;
    cc::Mangler m(&b);
    m.out.write(terminal::underscore_Z_mangled_name);
    if (y->sc == cc::AST_STORAGE_STATIC)
        m.out.write(terminal::L_internal_linkage);
    cc::mangle_source_name(&m, y->name);
    if (!f->n && !(f->flags & cc::AST_TYPE_FLAG_VARIADIC))
        m.out.write(itanium::builtin::void_);
    for (uint32_t i = 0; i < f->n; i++)
        cc::mangle_type(c, &m,
                        AST_QUALIFIED_TYPE_UNQUALIFIED(c->params[f->aux + i]));
    if (f->flags & cc::AST_TYPE_FLAG_VARIADIC)
        m.out.write(terminal::z_ellipsis);
    if (b.failed)
        return 0;
    keep = static_cast<char *>(cc::heap_allocate(c, b.n + 1));
    memcpy(keep, b.p, b.n);
    keep[b.n] = 0;
    si = c->nstr++;
    c->strs[si] =
        VCC_LITERAL(cstr, keep, (uint32_t)b.n + 1, 1, lex::LEX_TOKEN_STRING);
    return si + 1;
}

/* give an overloadable function its mangled name (unless it has an asm label) */
CC_PRIVATE void mangle_overload_name_set(cc::Context *c, uint32_t s)
{
    cc::sym *y = &c->syms[s];
    attrs a;

    if (y->attrs && c->attr[y->attrs].asmname)
        return;
    memset(&a, 0, sizeof(a));
    a.asmname = cc::mangle_overload(c, s);
    if (a.asmname)
        cc::attribute_apply_symbol(c, y, &a);
}

} // namespace cc
