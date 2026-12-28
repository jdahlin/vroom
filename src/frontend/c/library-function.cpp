/* vcc front end: clang's library builtins and standard functions, and implicit declarations of them */
#include <array>
#include <string_view>
#include "common/literal.h"
#include "port/cpu.h"
#include "cc-internal.h"
#include "libbuiltins.h"
#include "libfuncs.h"
#include "libnames.h"
#include "frontend/microsoft-long-double.h"

namespace cc
{

/* ---------------- library builtins (frontend/c/libbuiltins.h, from clang) ---------------- */

/* the tables are searched by bisection: each is in strcmp order of its names, none twice */
template <typename Table>
static consteval bool library_table_sorted(const Table &table)
{
    for (size_t i = 1; i < table.size(); i++)
        if (std::string_view(table[i - 1].name) >=
            std::string_view(table[i].name))
            return false;
    return true;
}
static_assert(library_table_sorted(library_builtins));
static_assert(library_table_sorted(library_functions));
static_assert(library_table_sorted(library_names));

/* one type of a clang builtin type string at *p (Builtins.def's encoding); false: not one vcc reads */
static bool library_signature_type(cc::Context *c, const char **p,
                                   cc::AstQualifiedType *out)
{
    const char *s = *p;
    int lng = 0, sgn = 0, uns = 0, cplx = 0;
    cc::AstQualifiedType t = 0;

    for (;; s++) {
        if (*s == 'L')
            lng++;
        else if (*s == 'S')
            sgn = 1;
        else if (*s == 'U')
            uns = 1;
        else if (*s == 'I')
            ; /* a required constant */
        else if (*s == 'X')
            cplx = 1;
        else
            break;
    }
    switch (*s++) {
    case 'v':
        t = cc::type_basic(cc::AstTypeVoid);
        break;
    case 'b':
        t = cc::type_basic(cc::AstTypeBool);
        break;
    case 'c': {
        int selected = 0;
        if (uns) {
            selected = cc::AstTypeUnsignedChar;
        } else if (sgn) {
            selected = cc::AstTypeSignedChar;
        } else {
            selected = cc::AstTypeChar;
        }
        t = cc::type_basic(selected);
    } break;
    case 's': {
        int selected_2 = 0;
        if (uns) {
            selected_2 = cc::AstTypeUnsignedShort;
        } else {
            selected_2 = cc::AstTypeShort;
        }
        t = cc::type_basic(selected_2);
    } break;
    case 'i': {
        int selected_3 = 0;
        if (lng == 0) {
            if (uns) {
                selected_3 = cc::AstTypeUnsignedInt;
            } else {
                selected_3 = cc::AstTypeInt;
            }
        } else if (lng == 1) {
            if (uns) {
                selected_3 = cc::AstTypeUnsignedLong;
            } else {
                selected_3 = cc::AstTypeLong;
            }
        } else if (lng == 2) {
            if (uns) {
                selected_3 = cc::AstTypeUnsignedLongLong;
            } else {
                selected_3 = cc::AstTypeLongLong;
            }
        } else if (uns) {
            selected_3 = cc::AstTypeUint128;
        } else {
            selected_3 = cc::AstTypeInt128;
        }
        t = cc::type_basic(selected_3);
    }
        lng = 0;
        break;
    case 'f':
        t = cc::type_basic(cc::AstTypeFloat);
        break;
    case 'd':
        if (lng > 1)
            return false; /* __float128 */
        {
            int selected_4 = 0;
            if (lng) {
                selected_4 = cc::AstTypeLongDouble;
            } else {
                selected_4 = cc::AstTypeDouble;
            }
            t = cc::type_basic(selected_4);
            lng = 0;
            break;
        }
    case 'z':
        t = c->t_size;
        break; /* size_t */
    case 'Y':
        t = c->t_ptrdiff;
        break; /* ptrdiff_t */
    case 'w':
        t = c->t_wchar;
        break;
    case 'P':
        t = cc::type_basic(cc::AstTypeVoid);
        break; /* FILE: only ever as P*, a void * */
    case 'W':
        t = cc::type_basic(cc::integer_64_kind(c, false));
        break; /* int64_t */
    case 'Z':
        t = cc::type_basic(cc::AstTypeInt);
        break; /* int32_t */
    default:
        return false;
    }
    if (lng)
        return false;
    if (cplx)
        t = cc::type_complex(c, t);
    for (;;) {
        if (*s == '*') {
            t = cc::type_pointer(c, t);
            s++;
            while (*s >= '0' && *s <= '9')
                s++; /* address space */
        } else if (*s == 'C' || *s == 'D' || *s == 'R') {
            t = cc::ast_qualified_type(cc::ast_type_index(t),
                                       cc::ast_type_qualifiers(t) |
                                           (*s == 'C' ? cc::AstQualifierConst
                                            : *s == 'D'
                                                ? cc::AstQualifierVolatile
                                                : cc::AstQualifierRestrict));
            s++;
        } else if (*s == '&') {
            return false;
        } else {
            break;
        }
    }
    *p = s;
    *out = t;
    return true;
}

/* a function type from a clang builtin type string (its result in *ret); false: not readable */
static bool library_signature_function_type(cc::Context *c, const char *p,
                                            cc::AstQualifiedType *fty,
                                            cc::AstQualifiedType *ret)
{
    std::array<cc::AstQualifiedType, 16> par;
    uint32_t np = 0;
    int fl = 0;

    if (!cc::library_signature_type(c, &p, ret))
        return false;
    while (*p) {
        if (*p == '.') {
            fl |= cc::AstTypeFlagVariadic;
            break;
        }
        if (np == 16 || !cc::library_signature_type(c, &p, &par[np]))
            return false;
        np++;
    }
    *fty = cc::type_function(c, *ret, par.data(), np, fl);
    return true;
}

/*
 * __builtin_X for a library function X that vcc has no code for: declared on
 * first use with clang's prototype, its symbol X (clang calls X unless it
 * folds or inlines it).  0: not a library builtin, or a type vcc cannot read.
 */
static const struct cc::LibraryBuiltinEntry *library_builtin_find(const char *n,
                                                                  size_t nl)
{
    size_t lo = 0, hi = std::size(cc::library_builtins);

    if (nl < 11 || memcmp(n, "__builtin_", 10))
        return nullptr;
    while (lo < hi) {
        size_t m = (lo + hi) / 2;
        int r = strncmp(cc::library_builtins[m].name, n, nl);

        if (r == 0 && cc::library_builtins[m].name[nl])
            r = 1;
        if (r == 0)
            return &cc::library_builtins[m];
        if (r < 0)
            lo = m + 1;
        else
            hi = m;
    }
    return nullptr;
}

/* The generated table gives disable flags stable indices within this binary.
 * Unknown names have no builtin semantics to disable. */
static_assert(std::size(cc::library_builtins) <=
                  cc::CcDisabledBuiltinWords * 64,
              "increase the disabled-builtin bitset for libbuiltins.h");

static const struct cc::LibraryBuiltinEntry *
library_disabled_find(const char *name, size_t len)
{
    std::array<char, 128> full;
    if (len + 11 > sizeof full)
        return nullptr;
    memcpy(full.data(), "__builtin_", 10);
    memcpy(full.data() + 10, name, len);
    full[len + 10] = 0;
    return cc::library_builtin_find(full.data(), len + 10);
}

void builtin_disable(uint64_t *bits, const char *name)
{
    const struct cc::LibraryBuiltinEntry *b =
        cc::library_disabled_find(name, strlen(name));
    if (b) {
        auto i = static_cast<size_t>(b - cc::library_builtins.data());
        bits[i / 64] |= UINT64_C(1) << (i % 64);
    }
}

CC_PRIVATE bool library_builtin_is_disabled(const cc::Options *o,
                                            const char *name, size_t len)
{
    uint64_t any = 0;
    for (auto disabled_builtin : o->disabled_builtins)
        any |= disabled_builtin;
    if (!any)
        return false;
    const struct cc::LibraryBuiltinEntry *b =
        cc::library_disabled_find(name, len);
    if (!b)
        return false;
    auto i = static_cast<size_t>(b - cc::library_builtins.data());
    return (o->disabled_builtins[i / 64] >> (i % 64)) & 1;
}

bool builtin_is_enabled(const cc::Options *o, const char *name, size_t length)
{
    return !o->no_builtin && !library_builtin_is_disabled(o, name, length);
}

/* __has_builtin: a library builtin vcc declares (the table holds only the readable ones) */
CC_PRIVATE bool library_builtin_is_known(const char *n)
{
    return cc::library_builtin_find(n, strlen(n)) != nullptr;
}

CC_PRIVATE const char *library_builtin_signature(const char *n)
{
    const struct cc::LibraryBuiltinEntry *b =
        cc::library_builtin_find(n, strlen(n));

    if (b) {
        return b->sig;
    }
    return nullptr;
}

/* the symbol of the library builtin n (with its __builtin_ prefix), NULL if the
   generated table has none of that name */
CC_PRIVATE const char *library_builtin_symbol(const char *n, size_t length)
{
    const struct cc::LibraryBuiltinEntry *b =
        cc::library_builtin_find(n, length);

    if (!b)
        return nullptr;
    /* the integer-power builtins name compiler-runtime helpers */
    if (!strcmp(b->name, "__builtin_powi"))
        return "__powidf2";
    if (!strcmp(b->name, "__builtin_powif"))
        return "__powisf2";
    return b->lib;
}

CC_PRIVATE uint32_t library_builtin_declare(cc::Context *c, uint32_t id,
                                            uint32_t loc)
{
    const struct cc::LibraryBuiltinEntry *b = cc::library_builtin_find(
        cc::identifier_string(id),
        static_cast<size_t>(cc::identifier_length(id)));

    if (!b)
        return 0;
    {
        cc::AstQualifiedType fty = 0, ret = 0;

        if (!cc::library_signature_function_type(c, b->sig, &fty, &ret))
            return 0;
        {
            cc::DeclarationSpecifiers ds = {
                .ty = ret, .sc = cc::AstStorageExtern, .loc = loc};
            cc::Declarator d = {.name = id, .loc = loc};
            uint32_t s = cc::declaration_bind(c, &ds, &d, fty, true);
            /* Integer-power builtins name compiler-runtime helpers, not C
			 * library functions named powi (which may be the caller itself). */
            const char *lib = b->lib;
            if (!strcmp(b->name, "__builtin_powi"))
                lib = "__powidf2";
            else if (!strcmp(b->name, "__builtin_powif"))
                lib = "__powisf2";
            else if (!strcmp(b->name, "__builtin_powil"))
                lib = cc::target_is_x86_64(c)      ? "__powixf2"
                      : cc::type_size(c, ret) == 8 ? "__powidf2"
                                                   : "__powitf2";
            if (c->o->microsoft_abi)
                lib = frontend::microsoft_library_function(lib);
            size_t ll = strlen(lib), pre = c->o->target == pp::PpDarwin ? 1 : 0;
            char *keep =
                static_cast<char *>(cc::heap_allocate(c, ll + pre + 1));
            Attrs a{};

            keep[0] = '_';
            memcpy(keep + pre, lib, ll + 1);
            memset(&a, 0, sizeof(a));
            a.asmname = c->nstr + 1;
            c->strs[c->nstr++] = VCC_LITERAL(
                Cstr, keep, (uint32_t)(ll + pre + 1), 1, lex::LexTokenString);
            cc::attribute_apply_symbol(c, &c->syms[s], &a);
            return s;
        }
    }
}

/* the type clang gives an implicitly declared library function (asin: double
   (double)), 0: not one (or -fno-builtin) */
CC_PRIVATE cc::AstQualifiedType library_implicit_type(cc::Context *c,
                                                      uint32_t id)
{
    std::array<char, 128> nm;
    const char *p = nullptr;
    cc::AstQualifiedType ret = 0;
    std::array<cc::AstQualifiedType, 16> par;
    uint32_t np = 0;
    int fl = 0, enc = 0;

    if (c->o->no_builtin ||
        cc::library_builtin_is_disabled(
            c->o, cc::identifier_string(id),
            static_cast<size_t>(cc::identifier_length(id))) ||
        static_cast<size_t>(cc::identifier_length(id)) >= sizeof nm)
        return 0;
    memcpy(nm.data(), cc::identifier_string(id),
           static_cast<size_t>(cc::identifier_length(id)));
    nm[static_cast<size_t>(cc::identifier_length(id))] = 0;
    if (!(p = cc::builtin_library_signature(nm.data(), &enc)))
        return 0;
    if (!enc)
        return cc::builtin_signature_function_type(c, p);
    if (!cc::library_signature_type(c, &p, &ret))
        return 0;
    while (*p) {
        if (*p == '.') {
            fl |= cc::AstTypeFlagVariadic;
            break;
        }
        if (np == 16 || !cc::library_signature_type(c, &p, &par[np]))
            return 0;
        np++;
    }
    return cc::type_function(c, ret, par.data(), np, fl);
}

CC_PRIVATE uint32_t library_implicit_declare(cc::Context *c, uint32_t id,
                                             uint32_t loc,
                                             cc::AstQualifiedType t)
{
    cc::DeclarationSpecifiers ds = {
        .ty = cc::type_at(c, t)->base, .sc = cc::AstStorageExtern, .loc = loc};
    cc::Declarator d = {.name = id, .loc = loc};

    return cc::declaration_bind(c, &ds, &d, t, c->depth == 0);
}

/* C89: a call to an undeclared id declares "extern int id();" in this scope */

CC_PRIVATE uint32_t implicit_function_declare(cc::Context *c, uint32_t id,
                                              uint32_t loc)
{
    cc::DeclarationSpecifiers ds = {.ty = cc::type_basic(cc::AstTypeInt),
                                    .sc = cc::AstStorageExtern,
                                    .loc = loc};
    cc::Declarator d = {.name = id, .loc = loc};

    return cc::declaration_bind(
        c, &ds, &d,
        cc::type_function(c, cc::type_basic(cc::AstTypeInt), nullptr, 0,
                          cc::AstTypeFlagNoPrototype),
        c->depth == 0);
}

/* ---------------- library functions and names with a header (D5.4) ---------------- */

/* clang's library functions with their header (frontend/c/libfuncs.h) and the
   other names standard headers declare (frontend/c/libnames.h, by hand) */

#define CC_LIBRARY_BSEARCH(tab, n, nl, out)                                    \
    do {                                                                       \
        size_t lo_ = 0, hi_ = std::size(tab);                                  \
        (out) = NULL;                                                          \
        while (lo_ < hi_) {                                                    \
            size_t m_ = (lo_ + hi_) / 2;                                       \
            int r_ = strncmp((tab)[m_].name, (n), (nl));                       \
            if (r_ == 0 && (tab)[m_].name[nl])                                 \
                r_ = 1;                                                        \
            if (r_ == 0) {                                                     \
                (out) = &(tab)[m_];                                            \
                break;                                                         \
            }                                                                  \
            if (r_ < 0)                                                        \
                lo_ = m_ + 1;                                                  \
            else                                                               \
                hi_ = m_;                                                      \
        }                                                                      \
    } while (0)

static const struct cc::LibraryFunctionEntry *
library_function_find(cc::Context *c, uint32_t id)
{
    const struct cc::LibraryFunctionEntry *f = nullptr;

    if (c->o->no_builtin || cc::library_builtin_is_disabled(
                                c->o, cc::identifier_string(id),
                                static_cast<size_t>(cc::identifier_length(id))))
        return nullptr; /* disabled builtins have no implicit library declaration */
    CC_LIBRARY_BSEARCH(cc::library_functions, cc::identifier_string(id),
                       (size_t)cc::identifier_length(id), f);
    if (f && f->gnu && c->o->strict_std) {
        return nullptr;
    }
    return f;
}

/* the standard header that declares id, or NULL */
CC_PRIVATE const char *library_header(cc::Context *c, uint32_t id)
{
    const struct cc::LibraryFunctionEntry *f = cc::library_function_find(c, id);
    const struct cc::LibraryNameEntry *n = nullptr;

    if (f)
        return f->hdr;
    CC_LIBRARY_BSEARCH(cc::library_names, cc::identifier_string(id),
                       (size_t)cc::identifier_length(id), n);
    if (n) {
        return n->hdr;
    }
    return nullptr;
}

/* "#include <hdr>" as a fix-it on d, where the file's includes are (or at its top) */
CC_PRIVATE void library_include_fixit(cc::Context *c, diag::Record *d,
                                      uint32_t loc, const char *hdr)
{
    uint32_t at = pp::include_point_find(c->p, loc);
    std::array<char, 96> b;

    if (at == UINT32_MAX)
        return;
    snprintf(b.data(), sizeof b, "#include <%s>\n", hdr);
    diag::record_fixit_add(pp::diagnostics(c->p), d, at, at, b.data(),
                           diag::ApplicabilityMaybe);
}

/*
 * A call to an undeclared library function (clang's Builtins with a header):
 * declared with the library's prototype, as clang, after clang's diagnostic
 * ("call to undeclared library function 'memcpy' with type ...", in C89 a
 * warning) and the note naming the header.  0: not one (or a prototype vcc
 * cannot read): the caller declares "int id()".
 */
CC_PRIVATE uint32_t library_function_declare(cc::Context *c, uint32_t id,
                                             uint32_t loc)
{
    static constexpr const char *const none[] = {nullptr};
    const struct cc::LibraryFunctionEntry *f = cc::library_function_find(c, id);
    cc::AstQualifiedType fty = 0, ret = 0;
    int lv = 0;

    if (!f || strchr(f->sig, 'P') ||
        !cc::library_signature_function_type(c, f->sig, &fty, &ret) ||
        !strcmp(f->name, "alloca"))
        return 0; /* FILE * parameters: vcc has no FILE; alloca is the builtin */
    /* C89, or -Wno-error=implicit-function-declaration: clang's warning; else an error */
    if (c->o->std == 89 || c->o->implicit_fn) {
        lv = diag::warning_level(pp::diagnostics(c->p),
                                 "implicit-function-declaration", true, none,
                                 loc);
    } else {
        lv = diag::LevelError;
    }
    if (lv >= 0) {
        const char *t = cc::tyname(c, fty);
        diag::Record *d = nullptr;

        diag::report_site_pc = port::return_address();
        if (lv == diag::LevelError)
            cc::report_error_limit(c), c->errors++;
        c->ndiag++;
        if (c->o->std == 89)
            d = diag::record_begin(
                pp::diagnostics(c->p), lv, loc,
                "implicitly declaring library function '%.*s' with type '%s'",
                cc::identifier_length(id), cc::identifier_string(id), t);
        else
            d = diag::record_begin(
                pp::diagnostics(c->p), lv, loc,
                "call to undeclared library function '%.*s' with type '%s'; "
                "ISO C99 and "
                "later do not support implicit function declarations",
                cc::identifier_length(id), cc::identifier_string(id), t);
        diag::record_flag_set(d, "implicit-function-declaration");
        d->werror =
            lv == diag::LevelError && (c->o->std == 89 || c->o->implicit_fn);
        cc::library_include_fixit(c, d, loc, f->hdr);
        diag::record_emit(pp::diagnostics(c->p), d);
        cc::report_note(c, loc,
                        "include the header <%s> or explicitly provide a "
                        "declaration for '%.*s'",
                        f->hdr, cc::identifier_length(id),
                        cc::identifier_string(id));
    }
    {
        cc::DeclarationSpecifiers ds = {
            .ty = ret, .sc = cc::AstStorageExtern, .loc = loc};
        cc::Declarator d = {.name = id, .loc = loc};

        return cc::declaration_bind(c, &ds, &d, fty, c->depth == 0);
    }
}

/* the declarations between a K&R definition's identifier list and its body */

} // namespace cc
