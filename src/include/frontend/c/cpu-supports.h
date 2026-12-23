/*
 * frontend/c/cpu-supports.h: the names __builtin_cpu_supports and
 * __builtin_cpu_is take, and what each reads of the tables the C runtime
 * fills (libgcc, compiler-rt); the one table of both front ends.
 */
#ifndef VCC_FRONTEND_C_CPU_SUPPORTS_H
#define VCC_FRONTEND_C_CPU_SUPPORTS_H

#include <string_view>

namespace cc
{

struct X86CpuQuery {
    std::string_view name;
    bool is; /* __builtin_cpu_is: the word compared with value */
    const char *table;
    int word, value;
};

/* NOLINTBEGIN(cppcoreguidelines-macro-usage, modernize-avoid-c-arrays): the
   generated table's lines, however many there are */
inline constexpr X86CpuQuery x86_cpu_queries[] = {
#define CPU_FEATURE(name, table, word, bit) {name, false, table, word, bit},
#define CPU_IS(name, table, word, value) {name, true, table, word, value},
#include "cpu-supports.inc"
#undef CPU_FEATURE
#undef CPU_IS
};
/* NOLINTEND(cppcoreguidelines-macro-usage, modernize-avoid-c-arrays) */

/* the entry of `name` as given to `is` (else supports); null: none */
constexpr const X86CpuQuery *x86_cpu_query(std::string_view name, bool is)
{
    for (const X86CpuQuery &entry : x86_cpu_queries)
        if (entry.is == is && entry.name == name)
            return &entry;
    return nullptr;
}

} // namespace cc

#endif
