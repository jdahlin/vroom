/*
 * x86-predefines.h: the x86-64 feature and CPU macros (__AVX2__, __znver3__ ...) for predef.c.
 *
 * Included by predef.c after the buffer type, so it needs `buf` and `bstr`.  The tables
 * (x86macros-data.h) are generated from clang by src/tools/gen-x86features.py; the functions here
 * emit `#undef` then `#define` for every feature macro whose required features are all in the job's
 * set, and the chosen CPU's own macros, so no LLVM library is needed at run time.
 */
#ifndef VCC_X86PREDEFINES_H
#define VCC_X86PREDEFINES_H
#include "arch/x64/x86features.h"
#include "frontend/pp/x86macros-data.h"

namespace driver
{
static inline void x86_macro_line_append(common::Buffer *pre, const char *name,
                                         const char *value)
{
    const char *selected = nullptr;
    if (value) {
        selected = "#define ";
    } else {
        selected = "#undef ";
    }
    common::buffer_string_append(pre, selected);
    common::buffer_string_append(pre, name);
    if (value) {
        common::buffer_string_append(pre, " ");
        common::buffer_string_append(pre, value);
    }
    common::buffer_string_append(pre, "\n");
}
static inline void x86_feature_predefines_append(common::Buffer *pre,
                                                 X86Features features,
                                                 const char *cpu)
{
    for (const auto &x86_feature_macro : x86_feature_macros) {
        driver::x86_macro_line_append(pre, x86_feature_macro.name, nullptr);
        if (x86_features_subset(x86_feature_macro.required, features))
            driver::x86_macro_line_append(pre, x86_feature_macro.name,
                                          x86_feature_macro.value);
    }
    for (const auto *x86_cpu_macro_name : x86_cpu_macro_names)
        driver::x86_macro_line_append(pre, x86_cpu_macro_name, nullptr);
    for (const auto &x86_cpu_macro : x86_cpu_macros)
        if (!strcmp(cpu, x86_cpu_macro.cpu))
            driver::x86_macro_line_append(pre, x86_cpu_macro.name,
                                          x86_cpu_macro.value);
}

} // namespace driver
#endif
