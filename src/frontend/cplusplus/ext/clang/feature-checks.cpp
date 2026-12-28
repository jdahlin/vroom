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
#include <algorithm>
#include <array>
#include <string_view>
#include <stdio.h>

#include "arch/x64/x86-builtins.h"
#include "../../cplusplus-internal.h"
#include "feature-checks.h"
#include "frontend/cplusplus/c-builtin-fold.h"
#include "frontend/cplusplus/c-front-end.h"
#include "frontend/cplusplus/print.h"
#include "frontend/cplusplus/compile.h"
#include "frontend/wasm-builtins.h"

namespace cplusplus
{

static bool has_constexpr_builtin(const ImplementationDefinedBehavior &b,
                                  const char *name, size_t length);

/* ---- the answers, from clang once (feature-checks.h) ------------------ */

namespace
{

/* a before b, or the same kind and operand: the order answer() bisects by */
constexpr bool check_not_after(const FeatureCheck &a, const FeatureCheck &b)
{
    if (a.kind != b.kind)
        return a.kind < b.kind;
    return std::string_view(a.operand) <= std::string_view(b.operand);
}

constexpr bool feature_checks_sorted()
{
    for (size_t i = 1; i < feature_checks.size(); i++)
        if (!check_not_after(feature_checks[i - 1], feature_checks[i]))
            return false;
    return true;
}
static_assert(feature_checks_sorted(),
              "feature-checks.h's rows are sorted by kind and operand");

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

/* the attributes clang has for WebAssembly alone (the table is arm64's) */
bool is_wasm_attribute(CheckKind kind, std::string_view name)
{
    constexpr std::string_view scope = "clang::";

    if (kind == CheckKind::CppAttribute || kind == CheckKind::CAttribute) {
        if (!name.starts_with(scope))
            return false;
        name.remove_prefix(scope.size());
    } else if (kind != CheckKind::Attribute) {
        return false;
    }
    return name == "export_name" || name == "import_module" ||
           name == "import_name";
}

int64_t answer(const ImplementationDefinedBehavior &b, CheckKind kind,
               const char *name, size_t n)
{
    if (b.wasm && is_wasm_attribute(kind, {name, n}))
        return 1;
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

/* builtins clang has and this front end does not: the answer is 0, so that a
   library takes its fallback */
static const auto builtins_not_had = std::to_array<const char *const>({
    "__builtin_neon_vaddh_f16", /* C's <arm_neon.h> only */
    "__builtin_neon_vsubh_f16",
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
    if (is_among({builtins_not_had.data(), builtins_not_had.size()}, name,
                 length))
        return 0;
    /* the table is aarch64's: an arm builtin is none on x86-64
       (__builtin_sponentry, __builtin_arm_*), as clang answers there */
    if (b.x86_64 &&
        ((length == 19 && !memcmp(name, "__builtin_sponentry", 19)) ||
         (length > 14 && !memcmp(name, "__builtin_arm_", 14))))
        return 0;
    if (length > 15 && !memcmp(name, "__builtin_wasm_", 15))
        return b.wasm &&
               memcmp(name, "__builtin_wasm_ref_",
                      std::min<size_t>(length, 19)) &&
               frontend::wasm_builtin_named(std::string_view(name, length));
    /* and these are x86-64's */
    if (b.x86_64 && !b.microsoft_abi &&
        ((length == 18 && !memcmp(name, "__builtin_cpu_init", 18)) ||
         (length == 16 && !memcmp(name, "__builtin_cpu_is", 16))))
        return 1;
    return answer(b, CheckKind::Builtin, name, length);
}

bool clang_has_builtin(const ImplementationDefinedBehavior &b, const char *name,
                       size_t length)
{
    return answer(b, CheckKind::Builtin, name, length) != 0;
}

/* whether the front end implements the builtin: the C front end's table, an
   atomic builtin, or a C library function's builtin */
static bool builtin_is_implemented(const char *name, size_t length)
{
    const char *signature = "", *symbol = "";
    bool clang_encoding = false;
    int written = 0, shape = 0;
    if (cc::ast_builder_builtin_signature(name, length) ||
        cc::ast_builder_atomic_shape(name, length, &written, &shape))
        return true;
    if (length > 10 && !memcmp(name, "__builtin_", 10))
        return cc::ast_builder_library_builtin(
            name + 10, length - 10, &signature, &clang_encoding, &symbol);
    return false;
}

/* ... one of x86-64's instructions */
static bool x86_builtin_is_implemented(const char *name, size_t length)
{
    std::string_view asked(name, length);
    return std::ranges::any_of(
        sema2::x86_builtin_table,
        [&](std::string_view spelling) { return spelling == asked; },
        &sema2::BuiltinDescriptor::spelling);
}

/* <arm_acle.h>'s functions that clang has as library builtins, on arm only */
static const auto arm_library_builtins = std::to_array<const char *const>({
    "__clear_cache",
    "__dmb",
    "__dsb",
    "__isb",
    "__sev",
    "__sevl",
    "__wfe",
    "__wfi",
    "__yield",
});

/* and x86-64's that no __builtin_ia32_ names (they need libgcc's cpu model,
   which a Microsoft target has not) */
static const auto x86_library_builtins = std::to_array<const char *const>({
    "__builtin_cpu_init",
    "__builtin_cpu_is",
});

/* whether the name is another target's builtin, or one that needs a feature
   the command line does not give, as clang answers */
static bool builtin_not_of_target(const ImplementationDefinedBehavior &b,
                                  const char *name, size_t length)
{
    auto starts = [&](const char *prefix) {
        size_t n = strlen(prefix);
        return length > n && !memcmp(name, prefix, n);
    };
    if (starts("__builtin_ia32_"))
        return !b.x86_64 || !b.x86_features ||
               !codegen::x86_builtin_available(name, length, *b.x86_features);
    if (is_among({x86_library_builtins.data(), x86_library_builtins.size()},
                 name, length))
        return !b.x86_64 || b.microsoft_abi;
    return b.x86_64 &&
           (is_among({arm_library_builtins.data(), arm_library_builtins.size()},
                     name, length) ||
            (length == 19 && !memcmp(name, "__builtin_sponentry", 19)) ||
            starts("__builtin_arm_") || starts("__builtin_neon_") ||
            starts("__builtin_sve_") || starts("__builtin_sme_"));
}

int64_t has_builtin(const ImplementationDefinedBehavior &b, const char *name,
                    size_t length)
{
    if (is_among({builtins_not_had.data(), builtins_not_had.size()}, name,
                 length))
        return 0;
    /* (cl's <stdarg.h> names it) */
    if (length == 10 && !memcmp(name, "__va_start", 10))
        return b.microsoft_extensions;
    /* (the table is aarch64's) */
    if (builtin_not_of_target(b, name, length))
        return 0;
    /* the table has the names clang was asked about; the front end's own
       tables have the rest of what it implements (__builtin_bswap32,
       __builtin_ia32_pause) */
    int64_t known = answer(b, CheckKind::Builtin, name, length);
    if (length > 15 && !memcmp(name, "__builtin_ia32_", 15))
        return x86_builtin_is_implemented(name, length);
    if (!known && builtin_is_implemented(name, length))
        return 1;
    return known;
}

bool clang_has_builtin(const ImplementationDefinedBehavior &b, const char *name,
                       size_t length)
{
    return answer(b, CheckKind::Builtin, name, length) != 0;
}

static bool has_constexpr_builtin(const ImplementationDefinedBehavior &b,
                                  const char *name, size_t length)
{
    /* folded by the front end itself ([meta.const.eval]), not an evaluator */
    if (length == 31 && !memcmp(name, "__builtin_is_constant_evaluated", 31))
        return true;
    if (length == 28 && !memcmp(name, "__builtin_is_within_lifetime", 28))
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
    std::string_view asked(name, length);
    /* (the table has Linux's answers: these are of Microsoft's ABI) */
    if (b.microsoft_abi && (asked == "empty_bases" || asked == "novtable"))
        return 1;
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
    b.microsoft_abi = o->ms_pragma != 0;
    if (o->cxx_dialect & (pp::CxxDialectChar8 | pp::CxxDialectNoChar8))
        b.char8_t_keyword = (o->cxx_dialect & pp::CxxDialectChar8) != 0;
    b.exceptions = !(o->cxx_dialect & pp::CxxDialectNoExceptions);
    b.rtti = !(o->cxx_dialect & pp::CxxDialectNoRtti);
    b.x86_64 = o->target == pp::PpLinuxX8664 || o->target == pp::PpWin64;
    b.wasm = pp::target_is_wasm(o->target);
    if (b.x86_64 && o->x86_features)
        b.x86_features = *o->x86_features;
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
        else if (!strcmp(arguments[i], "-fchar8_t"))
            dialect |= pp::CxxDialectChar8;
        else if (!strcmp(arguments[i], "-fno-char8_t"))
            dialect |= pp::CxxDialectNoChar8;
    o->cxx_dialect = dialect;
    o->cxx_feature = cplusplus::preprocessor_feature;
}
