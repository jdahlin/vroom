/*
 * lint-names.cpp: the names of rustc's lints (1.101), those that it has renamed,
 * and those that it no longer has: what `unknown_lints` and
 * `renamed_and_removed_lints` go by.  Taken from `rustc -W help` once.  (The
 * old names of rustdoc's own count as known.)
 */
module;

#include <array>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

static constexpr auto known = std::to_array<std::string_view>({
    "aarch64_softfloat_neon",
    "absolute_paths_not_starting_with_crate",
    "aligned_fields_in_packed",
    "ambiguous_associated_items",
    "ambiguous_derive_helpers",
    "ambiguous_glob_imported_traits",
    "ambiguous_glob_imports",
    "ambiguous_glob_reexports",
    "ambiguous_import_visibilities",
    "ambiguous_negative_literals",
    "ambiguous_panic_imports",
    "ambiguous_wide_pointer_comparisons",
    "anonymous_parameters",
    "arithmetic_overflow",
    "array_into_iter",
    "asm_sub_register",
    "async_fn_in_trait",
    "bad_asm_style",
    "bad_style",
    "bare_trait_objects",
    "binary_asm_labels",
    "bindings_with_variant_name",
    "boxed_slice_into_iter",
    "break_with_label_and_loop",
    "broken_intra_doc_links",
    "c_void_returns",
    "clashing_extern_declarations",
    "closure_returning_async_block",
    "coherence_leak_check",
    "conflicting_repr_hints",
    "confusable_idents",
    "const_evaluatable_unchecked",
    "const_item_interior_mutations",
    "const_item_mutation",
    "dangerous_implicit_autorefs",
    "dangling_pointers_from_locals",
    "dangling_pointers_from_temporaries",
    "dead_code",
    "dead_code_pub_in_binary",
    "default_overrides_default_fields",
    "deprecated",
    "deprecated_in_future",
    "deprecated_llvm_intrinsic",
    "deprecated_safe",
    "deprecated_safe_2024",
    "deprecated_where_clause_location",
    "deref_into_dyn_supertrait",
    "deref_nullptr",
    "double_negations",
    "drop_bounds",
    "dropping_copy_types",
    "dropping_references",
    "duplicate_features",
    "duplicate_macro_attributes",
    "duplicate_tools",
    "dyn_drop",
    "edition_2024_expr_fragment_specifier",
    "edition_future_compatibility",
    "elided_lifetimes_in_associated_constant",
    "elided_lifetimes_in_paths",
    "ellipsis_inclusive_range_patterns",
    "enum_intrinsics_non_enums",
    "explicit_builtin_cfgs_in_flags",
    "explicit_outlives_requirements",
    "exported_private_dependencies",
    "ffi_unwind_calls",
    "float_literal_f32_fallback",
    "for_loops_over_fallibles",
    "forbidden_lint_groups",
    "forgetting_copy_types",
    "forgetting_references",
    "function_casts_as_integer",
    "function_item_references",
    "future_incompatible",
    "fuzzy_provenance_casts",
    "hidden_glob_reexports",
    "if_let_rescope",
    "ill_formed_attribute_input",
    "impl_trait_overcaptures",
    "impl_trait_redundant_captures",
    "implicit_provenance_casts",
    "improper_ctypes",
    "improper_ctypes_definitions",
    "improper_gpu_kernel_arg",
    "incomplete_features",
    "incomplete_include",
    "ineffective_unstable_reexports",
    "ineffective_unstable_trait_impl",
    "inline_no_sanitize",
    "integer_to_ptr_transmutes",
    "internal_eq_trait_method_impls",
    "internal_features",
    "invalid_atomic_ordering",
    "invalid_codeblock_attributes",
    "invalid_doc_attributes",
    "invalid_from_utf8",
    "invalid_from_utf8_unchecked",
    "invalid_html_tags",
    "invalid_macro_export_arguments",
    "invalid_nan_comparisons",
    "invalid_null_arguments",
    "invalid_reference_casting",
    "invalid_runtime_symbol_definitions",
    "invalid_type_param_default",
    "invalid_value",
    "irrefutable_let_patterns",
    "keyword_idents",
    "keyword_idents_2018",
    "keyword_idents_2024",
    "large_assignments",
    "late_bound_lifetime_arguments",
    "legacy_derive_helpers",
    "let_underscore",
    "let_underscore_drop",
    "let_underscore_drop_guard",
    "let_underscore_lock",
    "linker_info",
    "linker_messages",
    "long_running_const_eval",
    "lossy_provenance_casts",
    "macro_expanded_macro_exports_accessed_by_absolute_paths",
    "macro_use_extern_crate",
    "malformed_diagnostic_attributes",
    "malformed_diagnostic_filters",
    "malformed_diagnostic_format_literals",
    "map_unit_fn",
    "meta_variable_misuse",
    "method_call_on_diverging_infer_var",
    "mismatched_lifetime_syntaxes",
    "misplaced_diagnostic_attributes",
    "missing_abi",
    "missing_copy_implementations",
    "missing_crate_level_docs",
    "missing_debug_implementations",
    "missing_doc_code_examples",
    "missing_docs",
    "missing_gpu_kernel_export_name",
    "missing_unsafe_on_extern",
    "mixed_script_confusables",
    "multiple_supertrait_upcastable",
    "must_not_suspend",
    "mutable_transmutes",
    "named_arguments_used_positionally",
    "named_asm_labels",
    "never_type_fallback_flowing_into_unsafe",
    "no_link_attributes",
    "no_mangle_const_items",
    "no_mangle_generic_items",
    "non_ascii_idents",
    "non_autolinks",
    "non_camel_case_types",
    "non_contiguous_range_endpoints",
    "non_exhaustive_omitted_patterns",
    "non_fmt_panics",
    "non_local_definitions",
    "non_shorthand_field_patterns",
    "non_snake_case",
    "non_upper_case_globals",
    "nonstandard_style",
    "noop_method_call",
    "opaque_hidden_inferred_bound",
    "out_of_scope_macro_calls",
    "overflowing_literals",
    "overlapping_range_endpoints",
    "partial_stack_protector",
    "path_statements",
    "patterns_in_fns_without_body",
    "private_bounds",
    "private_doc_tests",
    "private_interfaces",
    "private_intra_doc_links",
    "proc_macro_derive_resolution_fallback",
    "ptr_to_integer_transmute_in_consts",
    "pub_use_of_private_extern_crate",
    "raw_borrows_via_references",
    "recursion_depth_exceeding_limit",
    "redundant_imports",
    "redundant_lifetimes",
    "redundant_semicolons",
    "refining_impl_trait",
    "refining_impl_trait_internal",
    "refining_impl_trait_reachable",
    "renamed_and_removed_lints",
    "repeated_reprs",
    "repr_c_enums_larger_than_int",
    "repr_transparent_non_zst_fields",
    "resolving_to_items_shadowing_supertrait_items",
    "rtsan_nonblocking_async",
    "rust_2018_compatibility",
    "rust_2018_idioms",
    "rust_2021_compatibility",
    "rust_2021_incompatible_closure_captures",
    "rust_2021_incompatible_or_patterns",
    "rust_2021_prefixes_incompatible_syntax",
    "rust_2021_prelude_collisions",
    "rust_2024_compatibility",
    "rust_2024_guarded_string_incompatible_syntax",
    "rust_2024_incompatible_pat",
    "rust_2024_prelude_collisions",
    "self_constructor_from_outer_item",
    "semicolon_in_expressions_from_macros",
    "semicolon_in_expressions_from_non_local_macros",
    "shadowing_supertrait_items",
    "single_use_lifetimes",
    "special_module_name",
    "stable_features",
    "static_mut_refs",
    "suspicious_double_ref_op",
    "suspicious_runtime_symbol_definitions",
    "tail_call_track_caller",
    "tail_expr_drop_order",
    "text_direction_codepoint_in_comment",
    "text_direction_codepoint_in_literal",
    "trivial_bounds",
    "trivial_casts",
    "trivial_numeric_casts",
    "type_alias_bounds",
    "tyvar_behind_raw_pointer",
    "uncommon_codepoints",
    "unconditional_panic",
    "unconditional_recursion",
    "uncovered_param_in_projection",
    "undropped_manually_drops",
    "unevaluated_default_field_value",
    "unexpected_cfgs",
    "unfulfilled_lint_expectations",
    "ungated_async_fn_track_caller",
    "uninhabited_static",
    "unit_bindings",
    "unknown_crate_types",
    "unknown_diagnostic_attributes",
    "unknown_lints",
    "unknown_or_malformed_diagnostic_attributes",
    "unmarked_unchecked_type_aliases",
    "unnameable_test_items",
    "unnameable_types",
    "unnecessary_transmutes",
    "unpredictable_function_pointer_comparisons",
    "unqualified_local_imports",
    "unreachable_cfg_select_predicates",
    "unreachable_code",
    "unreachable_patterns",
    "unreachable_pub",
    "unsafe_attr_outside_unsafe",
    "unsafe_code",
    "unsafe_op_in_unsafe_fn",
    "unstable_features",
    "unstable_imports",
    "unstable_name_collisions",
    "unstable_syntax_pre_expansion",
    "unsupported_calling_conventions",
    "unused",
    "unused_allocation",
    "unused_assignments",
    "unused_associated_type_bounds",
    "unused_attributes",
    "unused_braces",
    "unused_comparisons",
    "unused_crate_dependencies",
    "unused_doc_comments",
    "unused_extern_crates",
    "unused_features",
    "unused_import_braces",
    "unused_imports",
    "unused_labels",
    "unused_lifetimes",
    "unused_macro_rules",
    "unused_macros",
    "unused_must_use",
    "unused_mut",
    "unused_parens",
    "unused_qualifications",
    "unused_results",
    "unused_unsafe",
    "unused_variables",
    "unused_visibilities",
    "useless_deprecated",
    "useless_ptr_null_checks",
    "uses_power_alignment",
    "varargs_without_pattern",
    "variant_size_differences",
    "warnings",
    "while_true",
    "x86_softfloat_sse",
});

struct OtherName {
    std::string_view name, other;
};

static constexpr auto renamed = std::to_array<OtherName>({
    {.name = "async_idents", .other = "keyword_idents_2018"},
    {.name = "bare_trait_object", .other = "bare_trait_objects"},
    {.name = "disjoint_capture_migration",
     .other = "rust_2021_incompatible_closure_captures"},
    {.name = "elided_lifetime_in_path", .other = "elided_lifetimes_in_paths"},
    {.name = "elided_named_lifetimes", .other = "mismatched_lifetime_syntaxes"},
    {.name = "exceeding_bitshifts", .other = "arithmetic_overflow"},
    {.name = "non_fmt_panic", .other = "non_fmt_panics"},
    {.name = "or_patterns_back_compat",
     .other = "rust_2021_incompatible_or_patterns"},
    {.name = "overlapping_patterns", .other = "overlapping_range_endpoints"},
    {.name = "redundant_semicolon", .other = "redundant_semicolons"},
    {.name = "repr_transparent_external_private_fields",
     .other = "repr_transparent_non_zst_fields"},
    {.name = "single_use_lifetime", .other = "single_use_lifetimes"},
    {.name = "static_mut_ref", .other = "static_mut_refs"},
    {.name = "temporary_cstring_as_ptr",
     .other = "dangling_pointers_from_temporaries"},
    {.name = "unstable_name_collision", .other = "unstable_name_collisions"},
    {.name = "unused_doc_comment", .other = "unused_doc_comments"},
    {.name = "unused_tuple_struct_fields", .other = "dead_code"},
});

/* ... and why it is gone */
static constexpr auto removed = std::to_array<OtherName>({
    {.name = "bad_repr",
     .other = "replaced with a generic attribute input check"},
    {.name = "dependency_on_unit_never_type_fallback",
     .other = "the code warned by this lint no longer compiles"},
    {.name = "raw_pointer_deriving",
     .other = "using derive with raw pointers is ok"},
    {.name = "unknown_features", .other = "replaced by an error"},
    {.name = "unsupported_fn_ptr_calling_conventions",
     .other = "converted into hard error"},
    {.name = "writes_through_immutable_pointer",
     .other = "converted into hard error"},
    {.name = "abi_unsupported_vector_types",
     .other = "converted into hard error, see "
              "<https://github.com/rust-lang/rust/issues/116558> for more "
              "information"},
    {.name = "box_pointers",
     .other = "it does not detect other kinds of allocations, and existed only "
              "for historical reasons"},
    {.name = "byte_slice_in_packed_struct_with_derive",
     .other = "converted into hard error, see issue #107457 "
              "<https://github.com/rust-lang/rust/issues/107457> for more "
              "information"},
    {.name = "cenum_impl_drop_cast",
     .other = "converted into hard error, see "
              "<https://github.com/rust-lang/rust/issues/73333> for more "
              "information"},
    {.name = "coerce_never",
     .other = "converted into hard error, see issue #48950 "
              "<https://github.com/rust-lang/rust/issues/48950> for more "
              "information"},
    {.name = "const_err",
     .other = "converted into hard error, see issue #71800 "
              "<https://github.com/rust-lang/rust/issues/71800> for more "
              "information"},
    {.name = "const_patterns_without_partial_eq",
     .other = "converted into hard error, see RFC #3535 "
              "<https://rust-lang.github.io/rfcs/"
              "3535-constants-in-patterns.html> for more information"},
    {.name = "deprecated_attr", .other = "use `deprecated` instead"},
    {.name = "deprecated_cfg_attr_crate_type_name",
     .other = "converted into hard error, see issue #91632 "
              "<https://github.com/rust-lang/rust/issues/91632> for more "
              "information"},
    {.name = "drop_with_repr_extern", .other = "drop flags have been removed"},
    {.name = "duplicate_macro_exports",
     .other = "converted into hard error, see issue #35896 "
              "<https://github.com/rust-lang/rust/issues/35896> for more "
              "information"},
    {.name = "duplicate_matcher_binding_name",
     .other = "converted into hard error, see issue #57742 "
              "<https://github.com/rust-lang/rust/issues/57742> for more "
              "information"},
    {.name = "const_eval_mutable_ptr_in_final_value",
     .other = "partially allowed now, otherwise turned into a hard error"},
    {.name = "extra_requirement_in_impl",
     .other = "converted into hard error, see issue #37166 "
              "<https://github.com/rust-lang/rust/issues/37166> for more "
              "information"},
    {.name = "fat_ptr_transmutes",
     .other = "was accidentally removed back in 2014"},
    {.name = "hr_lifetime_in_assoc_type",
     .other = "converted into hard error, see issue #33685 "
              "<https://github.com/rust-lang/rust/issues/33685> for more "
              "information"},
    {.name = "illegal_floating_point_constant_pattern",
     .other = "converted into hard error, see issue #36890 "
              "<https://github.com/rust-lang/rust/issues/36890> for more "
              "information"},
    {.name = "illegal_struct_or_enum_constant_pattern",
     .other = "converted into hard error, see issue #36891 "
              "<https://github.com/rust-lang/rust/issues/36891> for more "
              "information"},
    {.name = "implied_bounds_entailment",
     .other = "converted into hard error, see PR #117984 "
              "<https://github.com/rust-lang/rust/pull/117984> for more "
              "information"},
    {.name = "inaccessible_extern_crate",
     .other = "converted into hard error, see issue #36886 "
              "<https://github.com/rust-lang/rust/issues/36886> for more "
              "information"},
    {.name = "incoherent_fundamental_impls",
     .other = "converted into hard error, see issue #46205 "
              "<https://github.com/rust-lang/rust/issues/46205> for more "
              "information"},
    {.name = "indirect_structural_match",
     .other = "converted into hard error, see RFC #3535 "
              "<https://rust-lang.github.io/rfcs/"
              "3535-constants-in-patterns.html> for more information"},
    {.name = "illegal_floating_point_literal_pattern",
     .other = "no longer a warning, float patterns behave the same as `==`"},
    {.name = "inline_always_mismatching_target_features",
     .other = "replaced by a hard error for `#[inline(always)]` with "
              "`#[target_feature]`"},
    {.name = "intra_doc_link_resolution_failure",
     .other = "use `rustdoc::broken_intra_doc_links` instead"},
    {.name = "invalid_alignment",
     .other = "converted into hard error, see PR #104616 "
              "<https://github.com/rust-lang/rust/pull/104616> for more "
              "information"},
    {.name = "legacy_constructor_visibility",
     .other = "converted into hard error, see issue #39207 "
              "<https://github.com/rust-lang/rust/issues/39207> for more "
              "information"},
    {.name = "legacy_directory_ownership",
     .other = "converted into hard error, see issue #37872 "
              "<https://github.com/rust-lang/rust/issues/37872> for more "
              "information"},
    {.name = "legacy_imports",
     .other = "converted into hard error, see issue #38260 "
              "<https://github.com/rust-lang/rust/issues/38260> for more "
              "information"},
    {.name = "lifetime_underscore",
     .other = "converted into hard error, see issue #36892 "
              "<https://github.com/rust-lang/rust/issues/36892> for more "
              "information"},
    {.name = "missing_fragment_specifier",
     .other = "converted into hard error, see "
              "<https://github.com/rust-lang/rust/issues/40107> for more "
              "information"},
    {.name = "mutable_borrow_reservation_conflict",
     .other = "now allowed, see issue #59159 "
              "<https://github.com/rust-lang/rust/issues/59159> for more "
              "information"},
    {.name = "negate_unsigned", .other = "cast a signed value instead"},
    {.name = "nested_impl_trait",
     .other = "converted into hard error, see issue #59014 "
              "<https://github.com/rust-lang/rust/issues/59014> for more "
              "information"},
    {.name = "nontrivial_structural_match",
     .other = "no longer needed, see RFC #3535 "
              "<https://rust-lang.github.io/rfcs/"
              "3535-constants-in-patterns.html> for more information"},
    {.name = "overlapping_inherent_impls",
     .other = "converted into hard error, see issue #36889 "
              "<https://github.com/rust-lang/rust/issues/36889> for more "
              "information"},
    {.name = "parenthesized_params_in_types_and_modules",
     .other = "converted into hard error, see issue #42238 "
              "<https://github.com/rust-lang/rust/issues/42238> for more "
              "information"},
    {.name = "plugin_as_library",
     .other = "plugins have been deprecated and retired"},
    {.name = "pointer_structural_match",
     .other = "converted into hard error, see RFC #3535 "
              "<https://rust-lang.github.io/rfcs/"
              "3535-constants-in-patterns.html> for more information"},
    {.name = "private_in_public",
     .other = "replaced with another group of lints, see RFC "
              "<https://rust-lang.github.io/rfcs/2145-type-privacy.html> for "
              "more information"},
    {.name = "private_no_mangle_fns",
     .other = "no longer a warning, `#[no_mangle]` functions always exported"},
    {.name = "private_no_mangle_statics",
     .other = "no longer a warning, `#[no_mangle]` statics always exported"},
    {.name = "ptr_cast_add_auto_to_object",
     .other = "converted into hard error, see issue #127323 "
              "<https://github.com/rust-lang/rust/issues/127323> for more "
              "information"},
    {.name = "raw_pointer_derive",
     .other = "using derive with raw pointers is ok"},
    {.name = "resolve_trait_on_defaulted_unit",
     .other = "converted into hard error, see issue #48950 "
              "<https://github.com/rust-lang/rust/issues/48950> for more "
              "information"},
    {.name = "rustdoc", .other = "use `rustdoc::all` instead"},
    {.name = "safe_extern_statics",
     .other = "converted into hard error, see issue #36247 "
              "<https://github.com/rust-lang/rust/issues/36247> for more "
              "information"},
    {.name = "safe_packed_borrows",
     .other = "converted into hard error, see issue #82523 "
              "<https://github.com/rust-lang/rust/issues/82523> for more "
              "information"},
    {.name = "soft_unstable",
     .other = "the general soft-unstable mechanism has been removed"},
    {.name = "super_or_self_in_global_path",
     .other = "converted into hard error, see issue #36888 "
              "<https://github.com/rust-lang/rust/issues/36888> for more "
              "information"},
    {.name = "suspicious_auto_trait_impls",
     .other = "no longer needed, see issue #93367 "
              "<https://github.com/rust-lang/rust/issues/93367> for more "
              "information"},
    {.name = "transmute_from_fn_item_types",
     .other = "always cast functions before transmuting them"},
    {.name = "unaligned_references",
     .other = "converted into hard error, see issue #82523 "
              "<https://github.com/rust-lang/rust/issues/82523> for more "
              "information"},
    {.name = "undefined_naked_function_abi",
     .other = "converted into hard error, see PR #139001 "
              "<https://github.com/rust-lang/rust/issues/139001> for more "
              "information"},
    {.name = "unsigned_negation",
     .other = "replaced by negate_unsigned feature gate"},
    {.name = "unsupported_naked_functions",
     .other = "converted into hard error, see RFC 2972 "
              "<https://github.com/rust-lang/rfcs/blob/master/text/"
              "2972-constrained-naked.md> for more information"},
    {.name = "wasm_c_abi", .other = "the wasm C ABI has been fixed"},
    {.name = "where_clauses_object_safety",
     .other = "converted into hard error, see PR #125380 "
              "<https://github.com/rust-lang/rust/pull/125380> for more "
              "information"},
});

/* the lints that a feature has to ask for */
static constexpr auto unstable = std::to_array<OtherName>({
    {.name = "fuzzy_provenance_casts", .other = "strict_provenance_lints"},
    {.name = "lossy_provenance_casts", .other = "strict_provenance_lints"},
    {.name = "multiple_supertrait_upcastable",
     .other = "multiple_supertrait_upcastable"},
    {.name = "must_not_suspend", .other = "must_not_suspend"},
    {.name = "non_exhaustive_omitted_patterns",
     .other = "non_exhaustive_omitted_patterns_lint"},
    {.name = "test_unstable_lint", .other = "test_unstable_lint"},
});

static const std::string_view *find(common::VspanRange<const OtherName> in,
                                    std::string_view name)
{
    for (const OtherName &row : in)
        if (row.name == name)
            return &row.other;
    return nullptr;
}

const std::string_view *lint_renamed(std::string_view name)
{
    return find(renamed, name);
}

const std::string_view *lint_removed(std::string_view name)
{
    return find(removed, name);
}

const std::string_view *lint_feature(std::string_view name)
{
    return find(unstable, name);
}

bool is_lint_known(std::string_view name)
{
    bool is_known = false;
    for (const std::string_view one : known)
        is_known = is_known || one == name;
    return is_known;
}

} // namespace rust

} // extern "C++"
