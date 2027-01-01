/* vcc front end: clang's library builtins and standard functions, and implicit declarations of them */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include "common/literal.h"
#include "frontend/lex/keywords.h"
#include "frontend/spelling.h"
#include "frontend/cplusplus/c/library-builtins.h"
#include "libnames.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

/* ---------------- library builtins (frontend/cplusplus/c/library-builtins.h, generated from clang's) ---------------- */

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
static bool library_signature_type(Context *c, const char **p,
                                   AstQualifiedType *out)
{
    const char *s = *p;
    int lng = 0, sgn = 0, uns = 0, cplx = 0;
    AstQualifiedType t = 0;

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
        t = type_basic(AstTypeKind::Void);
        break;
    case 'b':
        t = type_basic(AstTypeKind::Bool);
        break;
    case 'c': {
        t = type_basic(uns   ? AstTypeKind::UnsignedChar
                       : sgn ? AstTypeKind::SignedChar
                             : AstTypeKind::Char);
    } break;
    case 's': {
        t = type_basic(uns ? AstTypeKind::UnsignedShort : AstTypeKind::Short);
    } break;
    case 'i': {
        AstTypeKind selected_3{};
        if (lng == 0) {
            if (uns) {
                selected_3 = AstTypeKind::UnsignedInt;
            } else {
                selected_3 = AstTypeKind::Int;
            }
        } else if (lng == 1) {
            if (uns) {
                selected_3 = AstTypeKind::UnsignedLong;
            } else {
                selected_3 = AstTypeKind::Long;
            }
        } else if (lng == 2) {
            if (uns) {
                selected_3 = AstTypeKind::UnsignedLongLong;
            } else {
                selected_3 = AstTypeKind::LongLong;
            }
        } else if (uns) {
            selected_3 = AstTypeKind::Uint128;
        } else {
            selected_3 = AstTypeKind::Int128;
        }
        t = type_basic(selected_3);
    }
        lng = 0;
        break;
    case 'f':
        t = type_basic(AstTypeKind::Float);
        break;
    case 'd':
        if (lng > 1)
            return false; /* __float128 */
        {
            t = type_basic(lng ? AstTypeKind::LongDouble : AstTypeKind::Double);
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
        t = type_basic(AstTypeKind::Void);
        break; /* FILE: only ever as P*, a void * */
    case 'W':
        t = type_basic(integer_64_kind(c, false));
        break; /* int64_t */
    case 'Z':
        t = type_basic(AstTypeKind::Int);
        break; /* int32_t */
    default:
        return false;
    }
    if (lng)
        return false;
    if (cplx)
        t = type_complex(c, t);
    for (;;) {
        if (*s == '*') {
            t = type_pointer(c, t);
            s++;
            while (*s >= '0' && *s <= '9')
                s++; /* address space */
        } else if (*s == 'C' || *s == 'D' || *s == 'R') {
            t = ast_qualified_type(ast_type_index(t),
                                   ast_type_qualifiers(t) |
                                       (*s == 'C'   ? AstQualifierConst
                                        : *s == 'D' ? AstQualifierVolatile
                                                    : AstQualifierRestrict));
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
static bool library_signature_function_type(Context *c, const char *p,
                                            AstQualifiedType *fty,
                                            AstQualifiedType *ret)
{
    std::array<AstQualifiedType, 16> par;
    uint32_t np = 0;
    int fl = 0;

    if (!library_signature_type(c, &p, ret))
        return false;
    while (*p) {
        if (*p == '.') {
            fl |= AstTypeFlagVariadic;
            break;
        }
        if (np == 16 || !library_signature_type(c, &p, &par[np]))
            return false;
        np++;
    }
    *fty = type_function(c, *ret, par.data(), np, fl);
    return true;
}

/*
 * __builtin_X for a library function X that vcc has no code for: declared on
 * first use with clang's prototype, its symbol X (clang calls X unless it
 * folds or inlines it).  0: not a library builtin, or a type vcc cannot read.
 */
static const struct LibraryBuiltinEntry *library_builtin_find(const char *n,
                                                              size_t nl)
{
    size_t lo = 0, hi = std::size(library_builtins);

    if (nl < 11 || memcmp(n, "__builtin_", 10))
        return {};
    while (lo < hi) {
        size_t m = (lo + hi) / 2;
        int r = strncmp(library_builtins[m].name, n, nl);

        if (r == 0 && library_builtins[m].name[nl])
            r = 1;
        if (r == 0)
            return &library_builtins[m];
        if (r < 0)
            lo = m + 1;
        else
            hi = m;
    }
    return {};
}

/* The generated table gives disable flags stable indices within this binary.
 * Unknown names have no builtin semantics to disable. */
static_assert(std::size(library_builtins) <= CcDisabledBuiltinWords * 64,
              "increase the disabled-builtin bitset for library-builtins.h");

static const struct LibraryBuiltinEntry *library_disabled_find(const char *name,
                                                               size_t len)
{
    std::array<char, 128> full;
    if (len + 11 > sizeof full)
        return {};
    memcpy(full.data(), "__builtin_", 10);
    memcpy(full.data() + 10, name, len);
    full[len + 10] = 0;
    return library_builtin_find(full.data(), len + 10);
}

void builtin_disable(uint64_t *bits, const char *name)
{
    const struct LibraryBuiltinEntry *b =
        library_disabled_find(name, strlen(name));
    if (b) {
        auto i = static_cast<size_t>(b - library_builtins.data());
        bits[i / 64] |= UINT64_C(1) << (i % 64);
    }
}

bool library_builtin_is_disabled(const Options *o, const char *name, size_t len)
{
    uint64_t any = 0;
    for (auto disabled_builtin : o->disabled_builtins)
        any |= disabled_builtin;
    if (!any)
        return false;
    const struct LibraryBuiltinEntry *b = library_disabled_find(name, len);
    if (!b)
        return false;
    auto i = static_cast<size_t>(b - library_builtins.data());
    return (o->disabled_builtins[i / 64] >> (i % 64)) & 1;
}

bool builtin_is_enabled(const Options *o, const char *name, size_t length)
{
    return !o->no_builtin && !library_builtin_is_disabled(o, name, length);
}

/* __has_builtin: a library builtin vcc declares (the table holds only the readable ones) */
bool library_builtin_is_known(const char *n)
{
    return !!library_builtin_find(n, strlen(n));
}

const char *library_builtin_signature(const char *n)
{
    const struct LibraryBuiltinEntry *b = library_builtin_find(n, strlen(n));

    if (b) {
        return b->sig;
    }
    return {};
}

/* the function type of a builtin of the generated table */
AstQualifiedType library_builtin_type(Context *c, const char *name)
{
    AstQualifiedType type = 0, result = 0;
    const char *signature = library_builtin_signature(name);

    if (signature)
        library_signature_function_type(c, signature, &type, &result);
    return type;
}

/* the symbol of the library builtin n (with its __builtin_ prefix), NULL if the
   generated table has none of that name */
const char *library_builtin_symbol(const char *n, size_t length)
{
    const struct LibraryBuiltinEntry *b = library_builtin_find(n, length);

    if (!b)
        return {};
    /* the integer-power builtins name compiler-runtime helpers */
    if (!strcmp(b->name, "__builtin_powi"))
        return "__powidf2";
    if (!strcmp(b->name, "__builtin_powif"))
        return "__powisf2";
    return b->lib;
}

uint32_t library_builtin_declare(Context *c, uint32_t id, uint32_t loc)
{
    const struct LibraryBuiltinEntry *b = library_builtin_find(
        identifier_string(id), static_cast<size_t>(identifier_length(id)));

    LibraryBuiltinEntry quad = {};
    AstQualifiedType fty = 0, ret = 0;
    if (!b) {
        fty = library_float128_type(c, id);
        if (!fty)
            return 0;
        ret = type_at(c, fty)->base;
        /* (an identifier's spelling is not terminated) */
        const std::string_view name = identifier_text(id);
        char *spelled = static_cast<char *>(heap_allocate(c, name.size() + 1));
        memcpy(spelled, name.data(), name.size());
        spelled[name.size()] = 0;
        quad.name = spelled;
        quad.lib = spelled + strlen("__builtin_");
        b = &quad;
    } else if (!library_signature_function_type(c, b->sig, &fty, &ret)) {
        return 0;
    }
    {
        {
            DeclarationSpecifiers ds = {
                .ty = ret, .sc = AstStorageClass::Extern, .loc = loc};
            Declarator d = {.name = id, .loc = loc};
            uint32_t s = declaration_bind(c, &ds, &d, fty, true);
            /* Integer-power builtins name compiler-runtime helpers, not C
			 * library functions named powi (which may be the caller itself). */
            const char *lib = b->lib;
            if (!strcmp(b->name, "__builtin_powi"))
                lib = "__powidf2";
            else if (!strcmp(b->name, "__builtin_powif"))
                lib = "__powisf2";
            else if (!strcmp(b->name, "__builtin_powil"))
                lib = target_is_x86_64(c)      ? "__powixf2"
                      : type_size(c, ret) == 8 ? "__powidf2"
                                               : "__powitf2";
            if (c->o->microsoft_abi)
                lib = frontend::microsoft_library_function(lib);
            /* [impl.clang]: macOS has exp10 by its reserved name alone */
            if (c->o->target == pp::PpDarwin) {
                if (!strcmp(lib, "exp10"))
                    lib = "__exp10";
                else if (!strcmp(lib, "exp10f"))
                    lib = "__exp10f";
            }
            size_t ll = strlen(lib), pre = c->o->target == pp::PpDarwin ? 1 : 0;
            char *keep = static_cast<char *>(heap_allocate(c, ll + pre + 1));
            Attrs a{};

            keep[0] = '_';
            memcpy(keep + pre, lib, ll + 1);
            memset(&a, 0, sizeof(a));
            a.asmname = c->nstr + 1;
            c->strs[c->nstr++] = VCC_LITERAL(
                Cstr, keep, (uint32_t)(ll + pre + 1), 1, lex::LexTokenString);
            attribute_apply_symbol(c, &c->syms[s], &a);
            return s;
        }
    }
}

/* the type clang gives an implicitly declared library function (asin: double
   (double)), 0: not one (or -fno-builtin) */
AstQualifiedType library_implicit_type(Context *c, uint32_t id)
{
    std::array<char, 128> nm;
    const char *p = {};
    AstQualifiedType type = 0, ret = 0;
    int enc = 0;

    if (c->o->no_builtin ||
        library_builtin_is_disabled(
            c->o, identifier_string(id),
            static_cast<size_t>(identifier_length(id))) ||
        static_cast<size_t>(identifier_length(id)) >= sizeof nm)
        return 0;
    memcpy(nm.data(), identifier_string(id),
           static_cast<size_t>(identifier_length(id)));
    nm[static_cast<size_t>(identifier_length(id))] = 0;
    if (!(p = builtin_library_signature(nm.data(), &enc)))
        return 0;
    if (!enc)
        return builtin_signature_function_type(c, p);
    if (!library_signature_function_type(c, p, &type, &ret))
        return 0;
    return type;
}

uint32_t library_implicit_declare(Context *c, uint32_t id, uint32_t loc,
                                  AstQualifiedType t)
{
    DeclarationSpecifiers ds = {
        .ty = type_at(c, t)->base, .sc = AstStorageClass::Extern, .loc = loc};
    Declarator d = {.name = id, .loc = loc};

    return declaration_bind(c, &ds, &d, t, c->depth == 0);
}

/* C89: a call to an undeclared id declares "extern int id();" in this scope */

uint32_t implicit_function_declare(Context *c, uint32_t id, uint32_t loc)
{
    DeclarationSpecifiers ds = {.ty = type_basic(AstTypeKind::Int),
                                .sc = AstStorageClass::Extern,
                                .loc = loc};
    Declarator d = {.name = id, .loc = loc};

    return declaration_bind(c, &ds, &d,
                            type_function(c, type_basic(AstTypeKind::Int), {},
                                          0, AstTypeFlagNoPrototype),
                            c->depth == 0);
}

/* ---------------- library functions and names with a header (D5.4) ---------------- */

/* clang's library functions with their header (frontend/cplusplus/c/library-builtins.h) and the
   other names standard headers declare (frontend/cplusplus/c/libnames.h, by hand) */

template <typename Table>
static const typename Table::value_type *
library_entry_find(const Table &table, std::string_view name)
{
    const auto at =
        std::ranges::lower_bound(table, name, {}, &Table::value_type::name);
    if (at == table.end() || at->name != name)
        return {};
    return &*at;
}

static const struct LibraryFunctionEntry *library_function_find(Context *c,
                                                                uint32_t id)
{
    if (c->o->no_builtin ||
        library_builtin_is_disabled(c->o, identifier_string(id),
                                    static_cast<size_t>(identifier_length(id))))
        return {}; /* disabled builtins have no implicit library declaration */
    const LibraryFunctionEntry *f = library_entry_find(
        library_functions,
        {identifier_string(id), static_cast<size_t>(identifier_length(id))});
    if (f && f->gnu && c->o->strict_std) {
        return {};
    }
    return f;
}

/* the standard header that declares id, or NULL */
const char *library_header(Context *c, uint32_t id)
{
    const struct LibraryFunctionEntry *f = library_function_find(c, id);

    if (f)
        return f->hdr;
    const LibraryNameEntry *n = library_entry_find(
        library_names,
        {identifier_string(id), static_cast<size_t>(identifier_length(id))});
    if (n) {
        return n->hdr;
    }
    return {};
}

/* "#include <hdr>" as a fix-it on d, where the file's includes are (or at its top) */
void library_include_fixit(Context *c, diag::Record *d, uint32_t loc,
                           const char *hdr)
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
uint32_t library_function_declare(Context *c, uint32_t id, uint32_t loc)
{
    const struct LibraryFunctionEntry *f = library_function_find(c, id);
    AstQualifiedType fty = 0, ret = 0;

    if (!f || strchr(f->sig, 'P') ||
        !library_signature_function_type(c, f->sig, &fty, &ret) ||
        !strcmp(f->name, "alloca"))
        return 0; /* FILE * parameters: vcc has no FILE; alloca is the builtin */
    /* C89, or -Wno-error=implicit-function-declaration: clang's warning; else an error */
    int lv = c->o->std == 89 || c->o->implicit_fn
                 ? diag::warning_level(pp::diagnostics(c->p),
                                       "implicit-function-declaration", true,
                                       {}, loc)
                 : diag::LevelError;
    if (lv >= 0) {
        const char *t = tyname(c, fty);

        diag::report_site_pc = port::return_address();
        if (lv == diag::LevelError)
            report_error_limit(c), c->errors++;
        c->ndiag++;
        diag::Record *d =
            c->o->std == 89
                ? diag::record_begin(pp::diagnostics(c->p), lv, loc,
                                     "implicitly declaring library function "
                                     "'%.*s' with type '%s'",
                                     identifier_length(id),
                                     identifier_string(id), t)
                : diag::record_begin(
                      pp::diagnostics(c->p), lv, loc,
                      "call to undeclared library function '%.*s' with type "
                      "'%s'; "
                      "ISO C99 and "
                      "later do not support implicit function declarations",
                      identifier_length(id), identifier_string(id), t);
        diag::record_flag_set(d, "implicit-function-declaration");
        d->werror =
            lv == diag::LevelError && (c->o->std == 89 || c->o->implicit_fn);
        library_include_fixit(c, d, loc, f->hdr);
        diag::record_emit(pp::diagnostics(c->p), d);
        report_note(c, loc,
                    "include the header <%s> or explicitly provide a "
                    "declaration for '%.*s'",
                    f->hdr, identifier_length(id), identifier_string(id));
    }
    {
        DeclarationSpecifiers ds = {
            .ty = ret, .sc = AstStorageClass::Extern, .loc = loc};
        Declarator d = {.name = id, .loc = loc};

        return declaration_bind(c, &ds, &d, fty, c->depth == 0);
    }
}

/* the declarations between a K&R definition's identifier list and its body */

} // namespace cc

std::string_view frontend::library_header_of(std::string_view name)
{
    if (const auto *f = cc::library_entry_find(cc::library_functions, name))
        return f->hdr;
    if (const auto *n = cc::library_entry_find(cc::library_names, name))
        return n->hdr;
    return {};
}

} // extern "C++"
