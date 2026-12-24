/*
 * feature-checks.cpp: [ext:clang_feature_checks] (clang Language
 * Extensions, Feature Checking Macros), function-like macros replaced by 1
 * or 0 (or a version) as clang has the thing named:
 *
 *   __has_feature(x) __has_extension(x)   a language feature, an extension
 *   __has_builtin(x)                       a builtin function or type trait
 *   __has_attribute(x)                     a GNU attribute __attribute__((x))
 *   __has_c_attribute(x)                   a C23 attribute [[x]]
 *   __has_declspec_attribute(x)            a Microsoft __declspec(x)
 *   __has_warning("-Wx")                   a warning group
 *   __is_identifier(x)                     x is no keyword
 *   __is_target_arch(x), __is_target_vendor(x), __is_target_os(x),
 *   __is_target_environment(x)             the target's parts
 *   __building_module(x)                   0: no modules are built
 *   __has_constexpr_builtin(x)             what the front end evaluates, as
 *                                          frontend/builtin-fold.h says, for a
 *                                          builtin it implements; clang's
 *                                          answer for one it does not
 *   __FLT_EVAL_METHOD__                    0 (clang_flt_eval_method)
 *
 * and [ext:clang_has_include_next] (__has_include_next, evaluated with
 * __has_include in if-section.cpp), clang_file_name_macro (__FILE_NAME__, the
 * presumed file name without its directory).  As [cpp.cond]/7 says of
 * __has_include, #ifdef sees each as a defined macro.
 */
#include <array>
#include <stdio.h>

#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/c-builtin-fold.h"
#include "frontend/cplusplus/c-front-end.h"
#include "frontend/cplusplus/builtin-registry.h"
#include "frontend/cplusplus/print.h"
#include "frontend/cplusplus/compile.h"

namespace cplusplus
{

static bool has_constexpr_builtin(const ImplementationDefinedBehavior &b,
                                  const char *name, size_t length);

/* ---- the answers, from clang once (feature-checks.inc) ---------------- */

namespace
{

enum class CheckKind : uint8_t {
    Attribute,
    Builtin,
    CAttribute,
    ConstexprBuiltin,
    CppAttribute,
    DeclspecAttribute,
    Extension,
    Feature
};

struct FeatureCheck {
    CheckKind kind;
    const char *operand;
    int64_t value;
    uint64_t variants;
};

constexpr auto feature_checks = std::to_array<FeatureCheck>({
#define FEATURE_CHECK(kind, operand, value, variants)                          \
    {CheckKind::kind, operand, value, variants},
#include "../../../parser/ext/clang/feature-checks.inc"
#undef FEATURE_CHECK
});

/* the variant bit of predefined-macros.inc's mode */
uint64_t check_variant(const ImplementationDefinedBehavior &b)
{
    static constexpr auto editions = std::to_array<StandardEdition>(
        {StandardEdition::Cplusplus98, StandardEdition::Cplusplus11,
         StandardEdition::Cplusplus14, StandardEdition::Cplusplus17,
         StandardEdition::Cplusplus20, StandardEdition::Cplusplus23,
         StandardEdition::Cplusplus26});
    unsigned e = 0;
    for (unsigned i = 0; i < 7; i++)
        if (b.edition == editions[i])
            e = i;
    bool char8_default = b.edition >= StandardEdition::Cplusplus20;
    return UINT64_C(1)
           << (((e * 2 + b.gnu_extensions) * 2 + b.microsoft_extensions) * 2 +
               (b.char8_t_keyword != char8_default));
}

int compare_check(CheckKind kind, const char *name, size_t n,
                  const FeatureCheck &c)
{
    if (kind < c.kind)
        return -1;
    if (kind > c.kind)
        return 1;
    int r = strncmp(name, c.operand, n);
    if (r)
        return r;
    if (c.operand[n])
        return -1;
    return 0;
}

int64_t answer(const ImplementationDefinedBehavior &b, CheckKind kind,
               const char *name, size_t n)
{
    size_t lo = 0, hi = std::size(feature_checks);
    uint64_t bit = check_variant(b);
    /* the rows of one operand are adjacent (one per value) */
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (compare_check(kind, name, n, feature_checks[mid]) > 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    for (; lo < std::size(feature_checks) &&
           !compare_check(kind, name, n, feature_checks[lo]);
         lo++)
        if (feature_checks[lo].variants & bit)
            return feature_checks[lo].value;
    return 0;
}

} // namespace

/* clang's answer for musttail does not hold here (claims_musttail) */
static bool target_without_musttail(const ImplementationDefinedBehavior &b,
                                    const char *musttail, const char *name,
                                    size_t length)
{
    return !b.claims_musttail && strlen(musttail) == length &&
           !memcmp(musttail, name, length);
}

bool has_feature(const ImplementationDefinedBehavior &b, const char *name,
                 size_t length, bool extension)
{
    /* (the options', not the edition's) */
    if (length == 14 && !memcmp(name, "cxx_exceptions", 14))
        return b.exceptions;
    if (length == 8 && !memcmp(name, "cxx_rtti", 8))
        return b.rtti;
    CheckKind kind = CheckKind::Feature;
    if (extension)
        kind = CheckKind::Extension;
    return answer(b, kind, name, length) != 0;
}

/* clang's calling conventions vcc does not have: preserve_none anywhere,
   preserve_most and preserve_all on a target without them
   (claims_preserve_most), so that a header takes its portable branch */
static bool convention_not_had(const ImplementationDefinedBehavior &b,
                               const char *name, size_t length)
{
    if (length > 7 && !memcmp(name, "clang::", 7))
        name += 7, length -= 7;
    if (length == 13 && !memcmp(name, "preserve_none", 13))
        return true;
    if (b.claims_preserve_most)
        return false;
    if (length == 13 && !memcmp(name, "preserve_most", 13))
        return true;
    return length == 12 && !memcmp(name, "preserve_all", 12);
}

bool gnu_attribute_known_to_clang(const ImplementationDefinedBehavior &b,
                                  const char *name, size_t length)
{
    return answer(b, CheckKind::Attribute, name, length) != 0;
}

int64_t has_gnu_attribute(const ImplementationDefinedBehavior &b,
                          const char *name, size_t length)
{
    if (target_without_musttail(b, "musttail", name, length) ||
        convention_not_had(b, name, length))
        return 0;
    return answer(b, CheckKind::Attribute, name, length);
}

/* builtins clang has and this front end does not, which libc++ tests
   with __has_builtin and has a fallback for: the answer is 0, so that
   libc++ takes the fallback (src/scripts/cxx-libcxx-builtins.py lists them) */
static const auto builtins_not_had = std::to_array<const char *const>({
    "__array_extent",
    "__builtin_invoke_r",
    "__builtin_clear_padding",
    "__builtin_is_implicit_lifetime",
    "__builtin_is_within_lifetime",
    "__builtin_lt_synthesizes_from_spaceship",
    "__builtin_ms_va_copy",
    "__builtin_ms_va_end",
    "__builtin_ms_va_start",
    "__builtin_operator_delete",
    "__builtin_operator_new",
    "__is_trivially_equality_comparable",
    "__is_trivially_relocatable",
});

/* ... and of those what -fsema2 does not have either */
static const auto sema2_builtins_not_had = std::to_array<const char *const>({
    "__builtin_ms_va_copy",
    "__builtin_ms_va_end",
    "__builtin_ms_va_start",
});

static bool is_among(CheckedSpan<const char *const> names, const char *name,
                     size_t length)
{
    size_t found = 0;
    for (const char *n : names)
        if (strlen(n) == length && !memcmp(n, name, length))
            found++;
    return found != 0;
}

int64_t has_builtin(const ImplementationDefinedBehavior &b, const char *name,
                    size_t length)
{
    CheckedSpan<const char *const> not_had(builtins_not_had.data(),
                                           builtins_not_had.size());
    if (b.sema2)
        not_had = {sema2_builtins_not_had.data(),
                   sema2_builtins_not_had.size()};
    if (is_among(not_had, name, length))
        return 0;
    /* the table is aarch64's: an arm builtin is none on x86-64
       (__builtin_sponentry, __builtin_arm_*), as clang answers there */
    if (b.x86_64 &&
        ((length == 19 && !memcmp(name, "__builtin_sponentry", 19)) ||
         (length > 14 && !memcmp(name, "__builtin_arm_", 14))))
        return 0;
    return answer(b, CheckKind::Builtin, name, length);
}

bool clang_has_builtin(const ImplementationDefinedBehavior &b, const char *name,
                       size_t length)
{
    return answer(b, CheckKind::Builtin, name, length) != 0;
}

/* whether the front end implements the builtin: the C front end's table,
   the registry of this front end, or a C library function's builtin */
static bool builtin_is_implemented(const char *name, size_t length)
{
    uint16_t row = 0;
    const char *signature = "", *symbol = "";
    bool clang_encoding = false;
    if (cc::ast_builder_builtin_signature(name, length) ||
        gnu_builtin_find(name, length, row))
        return true;
    if (length > 10 && !memcmp(name, "__builtin_", 10))
        return cc::ast_builder_library_builtin(
            name + 10, length - 10, &signature, &clang_encoding, &symbol);
    return false;
}

static bool has_constexpr_builtin(const ImplementationDefinedBehavior &b,
                                  const char *name, size_t length)
{
    /* folded by the front end itself ([meta.const.eval]), not an evaluator */
    if (length == 31 && !memcmp(name, "__builtin_is_constant_evaluated", 31))
        return true;
    /* (sema2's alone: the table's answer) */
    if (b.sema2 && length == 28 &&
        !memcmp(name, "__builtin_is_within_lifetime", 28))
        return answer(b, CheckKind::ConstexprBuiltin, name, length) != 0;
    int claim = vfold_claim(name, length, 1);
    if (claim >= 0)
        return claim != 0;
    /* a builtin the front end implements and no evaluator folds */
    if (builtin_is_implemented(name, length))
        return false;
    return answer(b, CheckKind::ConstexprBuiltin, name, length) != 0;
}

/* [cpp.cond]/6: "For other attributes recognized by the implementation,
   the value is implementation-defined": clang's; operand is scope::name */
int64_t clang_cpp_attribute_value(const ImplementationDefinedBehavior &b,
                                  const char *operand, size_t length,
                                  bool c_attribute)
{
    CheckKind kind = CheckKind::CppAttribute;
    if (c_attribute)
        kind = CheckKind::CAttribute;
    if (target_without_musttail(b, "clang::musttail", operand, length) ||
        convention_not_had(b, operand, length))
        return 0;
    return answer(b, kind, operand, length);
}

int64_t clang_declspec_attribute_value(const ImplementationDefinedBehavior &b,
                                       const char *name, size_t length)
{
    return answer(b, CheckKind::DeclspecAttribute, name, length);
}

} // namespace cplusplus

namespace cplusplus
{

/* the C preprocessor's feature queries (Opts::cxx_feature): the same
   answers as the front end's own preprocessor */
static long long preprocessor_feature(const pp::Opts *o, const char *query,
                                      const char *operand)
{
    struct Year {
        int year;
        StandardEdition edition;
    };
    static constexpr auto editions = std::to_array<Year>({
        {.year = 98, .edition = StandardEdition::Cplusplus98},
        {.year = 11, .edition = StandardEdition::Cplusplus11},
        {.year = 14, .edition = StandardEdition::Cplusplus14},
        {.year = 20, .edition = StandardEdition::Cplusplus20},
        {.year = 23, .edition = StandardEdition::Cplusplus23},
        {.year = 26, .edition = StandardEdition::Cplusplus26},
    });
    StandardEdition edition = StandardEdition::Cplusplus17;
    for (const auto &e : editions)
        if (o->cxx == e.year)
            edition = e.edition;
    ImplementationDefinedBehavior b =
        ImplementationDefinedBehavior::for_edition(
            edition, (o->cxx_dialect & pp::CxxDialectGnu) != 0);
    b.microsoft_extensions = (o->cxx_dialect & pp::CxxDialectMicrosoft) != 0;
    if (o->cxx_dialect & (pp::CxxDialectChar8 | pp::CxxDialectNoChar8))
        b.char8_t_keyword = (o->cxx_dialect & pp::CxxDialectChar8) != 0;
    b.exceptions = !(o->cxx_dialect & pp::CxxDialectNoExceptions);
    b.rtti = !(o->cxx_dialect & pp::CxxDialectNoRtti);
    b.sema2 = (o->cxx_dialect & pp::CxxDialectSema2) != 0;
    b.x86_64 = o->target == pp::PpLinuxX8664 || o->target == pp::PpWin64;
    b.claims_musttail = o->target == pp::PpLinuxX8664;
    b.claims_preserve_most = o->target != pp::PpWin64;

    size_t length = strlen(operand);
    if (!strcmp(query, "__has_builtin"))
        return has_builtin(b, operand, length);
    if (!strcmp(query, "__has_constexpr_builtin"))
        return has_constexpr_builtin(b, operand, length);
    /* an attribute may be scoped; clang takes __name__ for name */
    const char *name = operand, *scope = "";
    size_t scope_length = 0;
    if (const char *colons = strstr(operand, "::")) {
        scope = operand;
        scope_length = static_cast<size_t>(colons - operand);
        name = colons + 2;
        length = strlen(name);
    }
    if (!strcmp(query, "__has_cpp_attribute"))
        return cpp_attribute_value(b, scope, scope_length, name, length);
    if (length > 4 && name[0] == '_' && name[1] == '_' &&
        name[length - 1] == '_' && name[length - 2] == '_')
        name += 2, length -= 4;
    if (!strcmp(query, "__has_feature"))
        return has_feature(b, name, length, false);
    if (!strcmp(query, "__has_extension"))
        return has_feature(b, name, length, true);
    if (!strcmp(query, "__has_declspec_attribute"))
        return clang_declspec_attribute_value(b, name, length);
    OwnedBuffer full;
    if (scope_length)
        print(full.get(), Text{.data = scope, .length = scope_length}, "::");
    common::buffer_append(full.get(), name, length);
    if (!strcmp(query, "__has_c_attribute"))
        return clang_cpp_attribute_value(b, full.data(), full.size(), true);
    if (scope_length)
        return clang_cpp_attribute_value(b, full.data(), full.size(), false) !=
               0;
    return has_gnu_attribute(b, name, length);
}

} // namespace cplusplus

// NOLINTNEXTLINE(custom-module-namespace-function): compile.h declares it, global as its API
void cplusplus_feature_checks(pp::Opts *o, bool gnu,
                              const char *const *arguments, int count)
{
    unsigned dialect = 0;

    if (gnu)
        dialect |= pp::CxxDialectGnu;
    if (o->ms_pragma)
        dialect |= pp::CxxDialectMicrosoft;
    for (int i = 0; i < count; i++)
        if (!strcmp(arguments[i], "-fms-extensions"))
            dialect |= pp::CxxDialectMicrosoft;
        else if (!strcmp(arguments[i], "-fsema2"))
            dialect |= pp::CxxDialectSema2;
        else if (!strcmp(arguments[i], "-fchar8_t"))
            dialect |= pp::CxxDialectChar8;
        else if (!strcmp(arguments[i], "-fno-char8_t"))
            dialect |= pp::CxxDialectNoChar8;
    o->cxx_dialect = dialect;
    o->cxx_feature = cplusplus::preprocessor_feature;
}
