/* vtest dwarf: the sources that between them have every DWARF feature of every target, one
   "TARGET/LABEL/FILE" per row.  `vtest dwarf --coverage FILE -j 1` writes the rows again. */
#pragma once
#include <array>

namespace vtest_suite
{

inline constexpr auto dwarf_corpus = std::to_array<const char *>({
    "aarch64-linux-gnu/vcc/aapcs64_hfa.c",
    "aarch64-linux-gnu/vcc/aggregate_copy_forward.c",
    "aarch64-linux-gnu/vcc/alias_static_referenced.c",
    "aarch64-linux-gnu/vcc/array_constants.c",
    "aarch64-linux-gnu/vcc/asm_x86_fp_memory.c",
    "aarch64-linux-gnu/vcc/atomic_complex_incdec.c",
    "aarch64-linux-gnu/vcc/bitfield_cross_word.c",
    "aarch64-linux-gnu/vcc/bool_vector_reduce.c",
    "aarch64-linux-gnu/vcc/const_compound_members.c",
    "aarch64-linux-gnu/vcc/flat_declarators_labels.c",
    "aarch64-linux-gnu/vcc/frame_wide.c",
    "aarch64-linux-gnu/vcc/inline_alloca_lifetime.c",
    "aarch64-linux-gnu/vcc/parenthesized_function.c",
    "aarch64-linux-gnu/gcc-torture/20000914-1.c",
    "aarch64-linux-gnu/gcc-torture/20001024-1.c",
    "aarch64-linux-gnu/gcc-torture/20001203-2.c",
    "aarch64-linux-gnu/gcc-torture/20090113-3.c",
    "aarch64-linux-gnu/gcc-torture/enum-1.c",
    "x86_64-linux-gnu/vcc/aapcs64_hfa.c",
    "x86_64-linux-gnu/vcc/aggregate_copy_forward.c",
    "x86_64-linux-gnu/vcc/alias_static_referenced.c",
    "x86_64-linux-gnu/vcc/array_constants.c",
    "x86_64-linux-gnu/vcc/asm_x86_fp_memory.c",
    "x86_64-linux-gnu/vcc/atomic_complex_incdec.c",
    "x86_64-linux-gnu/vcc/bitfield_cross_word.c",
    "x86_64-linux-gnu/vcc/bool_vector_reduce.c",
    "x86_64-linux-gnu/vcc/const_compound_members.c",
    "x86_64-linux-gnu/vcc/flat_declarators_labels.c",
    "x86_64-linux-gnu/vcc/frame_wide.c",
    "x86_64-linux-gnu/vcc/inline_alloca_lifetime.c",
    "x86_64-linux-gnu/vcc/parenthesized_function.c",
    "x86_64-linux-gnu/gcc-torture/20000914-1.c",
    "x86_64-linux-gnu/gcc-torture/20001024-1.c",
    "x86_64-linux-gnu/gcc-torture/20001203-2.c",
    "x86_64-linux-gnu/gcc-torture/20090113-3.c",
    "x86_64-linux-gnu/gcc-torture/enum-1.c",
    "aarch64-linux-gnu/cxx/sema2-inline-code-with-debug-info.cpp",
    "aarch64-linux-gnu/cxx/vir-direct-always-inline-recursive.cpp",
    "aarch64-linux-gnu/cxx/always-inline-static-local.cpp",
    "aarch64-linux-gnu/cxx/over.built.template-conversion-compare.cpp",
    "x86_64-linux-gnu/cxx/sema2-inline-code-with-debug-info.cpp",
    "x86_64-linux-gnu/cxx/vir-direct-always-inline-recursive.cpp",
    "x86_64-linux-gnu/cxx/always-inline-static-local.cpp",
    "x86_64-linux-gnu/cxx/over.built.template-conversion-compare.cpp",
});

} // namespace vtest_suite
