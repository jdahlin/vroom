/*
 * cpp-attribute.cpp: __has_cpp_attribute's values ([cpp.cond]/6).
 */
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/print.h"

namespace cplusplus
{

/*
 * [cpp.cond]/6 Table 18: "__has_cpp_attribute values" of the attributes
 * the standard specifies; [cpp.cond]/6 "For other attributes recognized by
 * the implementation, the value is implementation-defined".
 */
int64_t cpp_attribute_value(const ImplementationDefinedBehavior &b,
                            const char *scope, size_t scope_length,
                            const char *name, size_t length)
{
    static constexpr struct {
        const char *name;
        int64_t value;
    } table18[] = {
        {.name = "carries_dependency", .value = 200809},
        {.name = "deprecated", .value = 201309},
        {.name = "fallthrough", .value = 201603},
        {.name = "likely", .value = 201803},
        {.name = "maybe_unused", .value = 201603},
        {.name = "no_unique_address", .value = 201803},
        {.name = "nodiscard", .value = 201907},
        {.name = "noreturn", .value = 200809},
        {.name = "unlikely", .value = 201803},
    };
    /* [impl.clang] __name__ is name, in an attribute-token and in its
       attribute-namespace (__gnu__::__const__ is gnu::const; clang's
       normalization of attribute names), except in std's */
    auto strip = [](const char *&s, size_t &n) {
        if (n > 4 && s[0] == '_' && s[1] == '_' && s[n - 1] == '_' &&
            s[n - 2] == '_')
            s += 2, n -= 4;
    };
    bool std_scope = scope_length == 3 && !memcmp(scope, "std", 3);
    strip(scope, scope_length);
    if (!std_scope)
        strip(name, length);
    /* [impl.clang] _Clang is the clang attribute-namespace (libc++'s
       [[_Clang::__preferred_name__(string)]]); NOT CLANG'S YET: only for
       preferred_name, which the analysis follows (__PRETTY_FUNCTION__'s
       std::string); for the others the answer stays 0, so libc++ does not
       write them */
    if (scope_length == 6 && !memcmp(scope, "_Clang", 6)) {
        if (!b.sema2 && (length != 14 || memcmp(name, "preferred_name", 14)))
            return 0;
        scope = "clang";
        scope_length = 5;
    }
    if (!scope_length)
        for (const auto &a : table18)
            if (strlen(a.name) == length && !memcmp(a.name, name, length))
                return a.value;
    /* [ext.clang] the attributes clang recognizes */
    if (!b.has(Extension::ClangFeatureChecks))
        return 0;
    OwnedBuffer full;
    if (scope_length)
        print(full.get(), Text{.data = scope, .length = scope_length}, "::");
    common::buffer_append(full.get(), name, length);
    return clang_cpp_attribute_value(b, full.data(), full.size(), false);
}

} // namespace cplusplus
