/*
 * gates.cpp: what only a crate with the right #![feature(...)] may use, E0658.
 *
 * The parser and the checker say where a feature is used (Unit::gate).  Which
 * the crate has is known when all of it is read, and the errors are given last:
 * a crate without the feature is checked as one that has it.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

/* a feature that comes with another one */
struct FeaturePair {
    std::string_view asked, given;
};
static constexpr auto implied = std::to_array<FeaturePair>({
    {.asked = "specialization", .given = "min_specialization"},
    {.asked = "arbitrary_self_types", .given = "arbitrary_self_types_pointers"},
    {.asked = "yield_expr", .given = "coroutines"},
    {.asked = "yield_expr", .given = "gen_blocks"},
    {.asked = "try_blocks_heterogeneous", .given = "try_blocks"},
    {.asked = "gca_min_const_items", .given = "gca_const_items"},
    {.asked = "gca_min_const_items", .given = "gca_adts"},
});

/* a name that only a feature gives, and what is said without */
struct Gate {
    std::string_view name, feature, what;
};

/* attributes (rustc_feature's BUILTIN_ATTRIBUTES); without a text it is an
   experimental feature */
static constexpr auto attribute_gates = std::to_array<Gate>({
    {.name = "allow_internal_unsafe",
     .feature = "allow_internal_unsafe",
     .what = "allow_internal_unsafe side-steps the unsafe_code lint"},
    {.name = "allow_internal_unstable",
     .feature = "allow_internal_unstable",
     .what = "allow_internal_unstable side-steps feature gating and stability "
             "checks"},
    {.name = "cfi_encoding", .feature = "cfi_encoding", .what = {}},
    {.name = "compiler_builtins",
     .feature = "compiler_builtins",
     .what = "the `#[compiler_builtins]` attribute is used to identify the "
             "`compiler_builtins` crate which contains compiler-rt intrinsics "
             "and will never be stable"},
    {.name = "const_continue", .feature = "loop_match", .what = {}},
    {.name = "coroutine", .feature = "coroutines", .what = {}},
    {.name = "coverage", .feature = "coverage_attribute", .what = {}},
    {.name = "custom_mir",
     .feature = "custom_mir",
     .what = "the `#[custom_mir]` attribute is just used for the Rust test "
             "suite"},
    {.name = "default_lib_allocator",
     .feature = "allocator_internals",
     .what = {}},
    {.name = "export_stable", .feature = "export_stable", .what = {}},
    {.name = "ffi_const", .feature = "ffi_const", .what = {}},
    {.name = "ffi_pure", .feature = "ffi_pure", .what = {}},
    {.name = "force_target_feature",
     .feature = "effective_target_features",
     .what = {}},
    {.name = "fundamental", .feature = "fundamental", .what = {}},
    {.name = "lang",
     .feature = "lang_items",
     .what = "lang items are subject to change"},
    {.name = "define_opaque",
     .feature = "type_alias_impl_trait",
     .what = "use of unstable library feature `type_alias_impl_trait`"},
    {.name = "linkage",
     .feature = "linkage",
     .what = "the `linkage` attribute is experimental and not portable across "
             "platforms"},
    {.name = "loop_match", .feature = "loop_match", .what = {}},
    {.name = "marker", .feature = "marker_trait_attr", .what = {}},
    {.name = "may_dangle",
     .feature = "dropck_eyepatch",
     .what = "`may_dangle` has unstable semantics and may be removed in the "
             "future"},
    {.name = "move_size_limit", .feature = "large_assignments", .what = {}},
    {.name = "must_not_suspend", .feature = "must_not_suspend", .what = {}},
    {.name = "needs_allocator", .feature = "allocator_internals", .what = {}},
    {.name = "needs_panic_runtime",
     .feature = "needs_panic_runtime",
     .what = {}},
    {.name = "no_core", .feature = "no_core", .what = {}},
    {.name = "panic_runtime", .feature = "panic_runtime", .what = {}},
    {.name = "patchable_function_entry",
     .feature = "patchable_function_entry",
     .what = {}},
    {.name = "pin_v2", .feature = "pin_ergonomics", .what = {}},
    {.name = "prelude_import",
     .feature = "prelude_import",
     .what = "`#[prelude_import]` is for use by rustc only"},
    {.name = "profiler_runtime",
     .feature = "profiler_runtime",
     .what = "the `#[profiler_runtime]` attribute is used to identify the "
             "`profiler_builtins` crate which contains the profiler runtime "
             "and will never be stable"},
    {.name = "register_attribute_tool", .feature = "register_tool", .what = {}},
    {.name = "register_lint_tool", .feature = "register_tool", .what = {}},
    {.name = "register_tool", .feature = "register_tool", .what = {}},
    {.name = "rustc_always_gca", .feature = "gca_min_const_items", .what = {}},
    {.name = "reexport_test_harness_main",
     .feature = "custom_test_frameworks",
     .what = "custom test frameworks are an unstable feature"},
    {.name = "rustc_align", .feature = "fn_align", .what = {}},
    {.name = "rustc_align_static", .feature = "static_align", .what = {}},
    {.name = "rustc_intrinsic",
     .feature = "intrinsics",
     .what = "the `#[rustc_intrinsic]` attribute is used to declare "
             "intrinsics as function items"},
    {.name = "rustc_unchecked_type_alias",
     .feature = "marked_unchecked_type_aliases",
     .what = {}},
    {.name = "sanitize", .feature = "sanitize", .what = {}},
    {.name = "test_case",
     .feature = "custom_test_frameworks",
     .what = "custom test frameworks are an unstable feature"},
    {.name = "test_runner",
     .feature = "custom_test_frameworks",
     .what = "custom test frameworks are an unstable feature"},
    {.name = "thread_local",
     .feature = "thread_local",
     .what = "`#[thread_local]` is an experimental feature, and does not "
             "currently handle destructors"},
});

/* conditions of #[cfg], which are named in the text */
static constexpr auto condition_gates = std::to_array<Gate>({
    {.name = "contract_checks", .feature = "cfg_contract_checks", .what = {}},
    {.name = "emscripten_wasm_eh",
     .feature = "cfg_emscripten_wasm_eh",
     .what = {}},
    {.name = "fmt_debug", .feature = "fmt_debug", .what = {}},
    {.name = "overflow_checks", .feature = "cfg_overflow_checks", .what = {}},
    {.name = "relocation_model", .feature = "cfg_relocation_model", .what = {}},
    {.name = "sanitize", .feature = "cfg_sanitize", .what = {}},
    {.name = "sanitizer_cfi_generalize_pointers",
     .feature = "cfg_sanitizer_cfi",
     .what = {}},
    {.name = "sanitizer_cfi_normalize_integers",
     .feature = "cfg_sanitizer_cfi",
     .what = {}},
    {.name = "target_has_atomic_load_store",
     .feature = "cfg_target_has_atomic",
     .what = {}},
    {.name = "target_has_reliable_f128",
     .feature = "cfg_target_has_reliable_f16_f128",
     .what = {}},
    {.name = "target_has_reliable_f128_math",
     .feature = "cfg_target_has_reliable_f16_f128",
     .what = {}},
    {.name = "target_has_reliable_f16",
     .feature = "cfg_target_has_reliable_f16_f128",
     .what = {}},
    {.name = "target_has_reliable_f16_math",
     .feature = "cfg_target_has_reliable_f16_f128",
     .what = {}},
    {.name = "target_object_format",
     .feature = "cfg_target_object_format",
     .what = {}},
    {.name = "target_thread_local",
     .feature = "cfg_target_thread_local",
     .what = {}},
    {.name = "ub_checks", .feature = "cfg_ub_checks", .what = {}},
    {.name = "version", .feature = "cfg_version", .what = {}},
});

/* calling conventions, without -unwind */
static constexpr auto convention_gates = std::to_array<Gate>({
    {.name = "avr-interrupt", .feature = "abi_avr_interrupt", .what = {}},
    {.name = "avr-non-blocking-interrupt",
     .feature = "abi_avr_interrupt",
     .what = {}},
    {.name = "cmse-nonsecure-call",
     .feature = "abi_cmse_nonsecure_call",
     .what = {}},
    {.name = "cmse-nonsecure-entry",
     .feature = "cmse_nonsecure_entry",
     .what = {}},
    {.name = "gpu-kernel", .feature = "abi_gpu_kernel", .what = {}},
    {.name = "msp430-interrupt", .feature = "abi_msp430_interrupt", .what = {}},
    {.name = "ptx-kernel", .feature = "abi_ptx", .what = {}},
    {.name = "riscv-interrupt-m", .feature = "abi_riscv_interrupt", .what = {}},
    {.name = "riscv-interrupt-s", .feature = "abi_riscv_interrupt", .what = {}},
    {.name = "rust-call", .feature = "unboxed_closures", .what = {}},
    {.name = "rust-cold", .feature = "rust_cold_cc", .what = {}},
    {.name = "rust-preserve-none",
     .feature = "rust_preserve_none_cc",
     .what = {}},
    {.name = "swift", .feature = "abi_swift", .what = {}},
    {.name = "llvm-intrinsic", .feature = "link_llvm_intrinsics", .what = {}},
    {.name = "vectorcall", .feature = "abi_vectorcall", .what = {}},
    {.name = "x86-interrupt", .feature = "abi_x86_interrupt", .what = {}},
});

/* the library's macros, whose texts all begin alike */
static constexpr auto macro_gates = std::to_array<Gate>({
    {.name = "concat_bytes", .feature = "concat_bytes", .what = {}},
    {.name = "contracts", .feature = "contracts", .what = {}},
    {.name = "deref",
     .feature = "deref_patterns",
     .what = "placeholder syntax for deref patterns"},
    {.name = "format_args_nl",
     .feature = "format_args_nl",
     .what = "`format_args_nl` is only for internal language use and is "
             "subject to change"},
    {.name = "gca", .feature = "gca_min_const_items", .what = {}},
    {.name = "log_syntax",
     .feature = "log_syntax",
     .what = "`log_syntax!` is not stable enough for use and is subject to "
             "change"},
    {.name = "pattern_type", .feature = "pattern_type_macro", .what = {}},
    {.name = "trace_macros",
     .feature = "trace_macros",
     .what = "`trace_macros` is not stable enough for use and is subject to "
             "change"},
    {.name = "type_ascribe",
     .feature = "type_ascription",
     .what = "placeholder syntax for type ascription"},
});

template <size_t Size>
static const Gate *gate_of(const Unit &unit,
                           const std::array<Gate, Size> &gates, Name name)
{
    const std::string_view text(unit.text_of(name),
                                static_cast<size_t>(unit.length_of(name)));
    for (const Gate &g : gates)
        if (g.name == text)
            return &g;
    return nullptr;
}

void Unit::gate(const Module &in, Location at, std::string_view feature,
                std::string_view what)
{
    if (!in.in_core && !is_in_core(at))
        gated.push_back(
            {.crate = in.root(), .at = at, .feature = feature, .what = what});
}

void Unit::require_feature(const Module &in, Location at,
                           std::string_view feature, std::string_view what)
{
    if (!in.in_core && !is_in_core(at) && !has_feature(*in.root(), feature))
        error(at, "E0658", "%.*s", static_cast<int>(what.size()), what.data());
}

/* before, name, after as one text */
std::string_view Unit::joined(std::string_view before, std::string_view name,
                              std::string_view after)
{
    OwnedArray<char> text;
    for (const std::string_view part : {before, name, after})
        for (const char c : part)
            text.push_back(c);
    const List<char> kept = lasting().list(text);
    return {kept.items, kept.count};
}

bool Unit::has_feature(const Module &crate, std::string_view feature) const
{
    bool has = false;
    for (const Name given : crate.features) {
        const std::string_view text(text_of(given),
                                    static_cast<size_t>(length_of(given)));
        has = has || text == feature;
        for (const FeaturePair &pair : implied)
            has = has || (pair.asked == feature && pair.given == text);
    }
    return has;
}

void Unit::drop_refusals(uint32_t first)
{
    uint32_t kept = first;
    for (uint32_t i = first; i < gated.size(); i++)
        if (!gated[i].feature.empty() && !gated[i].is_of_item)
            gated[kept++] = gated[i];
    gated.resize(kept);
}

void Unit::report_gates()
{
    for (const Gated &g : gated)
        if (!has_feature(*g.crate, g.feature))
            error(g.at, g.code, "%.*s", static_cast<int>(g.what.size()),
                  g.what.data());
    gated.clear();
}

/* ---- the parser's ---- */

void Parser::gate(Location at, std::string_view feature, std::string_view what)
{
    /* (what a macro only matches is parsed again where it is used) */
    if (!matching && !failed)
        unit.gate(*scope, at, feature, what);
}

void Parser::refuse(Location at, const char *code, std::string_view what)
{
    if (!matching && !failed && !scope->in_core)
        unit.gated.push_back(
            {.crate = scope->root(), .at = at, .what = what, .code = code});
}

void Parser::gate_attribute(Location at, Name name)
{
    if (const Gate *g = gate_of(unit, attribute_gates, name)) {
        if (g->what.empty())
            gate(at, g->feature,
                 unit.joined("the `#[", g->name,
                             "]` attribute is an experimental feature"));
        else
            gate(at, g->feature, g->what);
        return;
    }
    const std::string_view text(unit.text_of(name),
                                static_cast<size_t>(unit.length_of(name)));
    for (const std::string_view stability :
         {"stable", "unstable", "rustc_const_stable", "rustc_const_unstable",
          "rustc_const_stable_indirect", "rustc_default_body_unstable",
          "rustc_allowed_through_unstable_modules"})
        if (text == stability) {
            const uint32_t before = unit.gated.size();
            gate(at, "staged_api",
                 "stability attributes may not be used outside of the "
                 "standard library");
            if (unit.gated.size() > before)
                unit.gated.back().code = "E0658";
            return;
        }
    if (text.starts_with("rustc_"))
        gate(at, "rustc_attrs", "use of an internal attribute");
}

void Parser::gate_generic_constant()
{
    if (at(TokenKind::Less) || at(TokenKind::Where))
        gate(current.at, "generic_const_items",
             "generic const items are experimental");
}

void Parser::gate_qualified(const Path &p)
{
    if (p.of)
        gate(p.at, "more_qualified_paths",
             "usage of qualified paths in this context is experimental");
}

void Parser::gate_condition(Location at, Name name)
{
    if (const Gate *g = gate_of(unit, condition_gates, name))
        gate(at, g->feature,
             unit.joined("`cfg(", g->name,
                         ")` is experimental and subject to change"));
}

void Parser::gate_convention(Location at, Name name)
{
    const Gate *g = gate_of(unit, convention_gates, name);
    if (!g)
        return;
    std::string_view after = "\" ABI is experimental and subject to change";
    if (g->name == "llvm-intrinsic")
        after = "\" ABI is an implementation detail and perma-unstable";
    gate(at, g->feature, unit.joined("the extern \"", g->name, after));
}

void Parser::gate_macro(Location at, Name name)
{
    const Gate *g = gate_of(unit, macro_gates, name);
    if (!g)
        return;
    const std::string_view text =
        unit.joined("use of unstable library feature `", g->feature, "`");
    if (g->what.empty())
        gate(at, g->feature, text);
    else
        gate(at, g->feature, unit.joined(text, ": ", g->what));
}

} // namespace rust

} // extern "C++"
