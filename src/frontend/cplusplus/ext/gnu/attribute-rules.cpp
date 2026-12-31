/*
 * attribute-rules.cpp: [ext:gnu_attributes] the GNU and clang attributes that
 * have a meaning here, for the parser: where an attribute without one stands,
 * it goes on; what the meaning is, sema/rules/declaration/attributes.cpp says.
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string_view>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/* GCC manual 6.33 Declaring Attributes of Functions, 6.34 Specifying
   Attributes of Variables: by spelling, in order (each also as __name__) */
static constexpr auto with_effect = std::to_array<std::string_view>({
    "abi_tag",
    "acquire_capability",
    "acquire_shared_capability",
    "acquired_after",
    "acquired_before",
    "alias",
    "aligned",
    "allocator",
    "always_inline",
    "analyzer_noreturn",
    "artificial",
    "assert_capability",
    "assert_exclusive_lock",
    "assert_shared_capability",
    "assert_shared_lock",
    "assume_aligned",
    "availability",
    "callable_when",
    "callback",
    "capability",
    "cf_consumed",
    "cf_returns_retained",
    "cfi_canonical_jump_table",
    "cleanup",
    "cold",
    "constructor",
    "consumable",
    "consumable_auto_cast_state",
    "consumable_set_state_on_read",
    "deprecated",
    "destructor",
    "diagnose_if",
    "disable_tail_calls",
    "enable_if",
    "enum_extensibility",
    "error",
    "exclude_from_explicit_instantiation",
    "exclusive_lock_function",
    "exclusive_locks_required",
    "exclusive_trylock_function",
    "export_name",
    "flag_enum",
    "flatten",
    "format",
    "format_arg",
    "gnu_inline",
    "guarded_by",
    "guarded_var",
    "hot",
    "ifunc",
    "import_module",
    "import_name",
    "init_priority",
    "internal_linkage",
    "interrupt",
    "leaf",
    "lock_returned",
    "lockable",
    "locks_excluded",
    "malloc",
    "malloc_span",
    "may_alias",
    "maybe_unused",
    "min_vector_width",
    "minsize",
    "mode",
    "modular_format",
    "no_caller_saved_registers",
    "no_destroy",
    "no_icf",
    "no_instrument_function",
    "no_profile_instrument_function",
    "no_reorder",
    "no_sanitize",
    "no_sanitize_address",
    "no_sanitize_memory",
    "no_sanitize_thread",
    "no_speculative_load_hardening",
    "no_split_stack",
    "no_stack_protector",
    "no_thread_safety_analysis",
    "noalias",
    "noclone",
    "noderef",
    "noescape",
    "noinline",
    "noipa",
    "nonstring",
    "not_tail_called",
    "nothrow",
    "novtable",
    "optnone",
    "overloadable",
    "packed",
    "param_typestate",
    "pass_dynamic_object_size",
    "pass_object_size",
    "preferred_type",
    "preserve_all",
    "preserve_most",
    "pt_guarded_by",
    "pt_guarded_var",
    "reentrant_capability",
    "reinitializes",
    "release_capability",
    "release_generic_capability",
    "release_shared_capability",
    "require_constant_initialization",
    "requires_capability",
    "requires_shared_capability",
    "restrict",
    "retain",
    "return_typestate",
    "returns_twice",
    "scoped_lockable",
    "section",
    "selectany",
    "sentinel",
    "set_typestate",
    "shared_lock_function",
    "shared_locks_required",
    "shared_trylock_function",
    "speculative_load_hardening",
    "swift_attr",
    "target",
    "target_version",
    "test_typestate",
    "tls_model",
    "try_acquire_capability",
    "try_acquire_shared_capability",
    "type_visibility",
    "unavailable",
    "uninitialized",
    "unlock_function",
    "used",
    "using_if_exists",
    "vector_size",
    "visibility",
    "warn_unused",
    "warn_unused_result",
    "warning",
    "weak",
    "weak_import",
    "weakref",
    "xray_always_instrument",
    "xray_log_args",
    "xray_never_instrument",
});
/* ... that change nothing the standard syntax's rules do not already say */
static constexpr auto without_effect = std::to_array<std::string_view>({
    "alloc_align",
    "alloc_size",
    "cdecl",
    "const",
    "dllexport",
    "dllimport",
    "fastcall",
    "nodebug",
    "nonnull",
    "noreturn",
    "pascal",
    "pure",
    "regparm",
    "returns_nonnull",
    "stdcall",
    "thiscall",
    "transparent_union",
    "unused",
});
static_assert(std::ranges::is_sorted(with_effect) &&
              std::ranges::is_sorted(without_effect));

/* "You may optionally specify attribute names with __ preceding and following
   the name." */
static std::string_view attribute_name(const char *name, size_t length)
{
    std::string_view s(name, length);
    if (length > 4 && s.starts_with("__") && s.ends_with("__")) {
        s.remove_prefix(2);
        s.remove_suffix(2);
    }
    return s;
}

bool gnu_attribute_rule_has_effect(const char *name, size_t length)
{
    return std::ranges::binary_search(with_effect,
                                      attribute_name(name, length));
}

bool gnu_attribute_has_rule(const char *name, size_t length)
{
    return gnu_attribute_rule_has_effect(name, length) ||
           std::ranges::binary_search(without_effect,
                                      attribute_name(name, length));
}

bool has_gnu_attribute(const SyntaxTree &tree, NodeIndex n)
{
    if (tree[n].kind == SyntaxKind::GnuAttributeSpecifier)
        return true;
    if (tree[n].kind != SyntaxKind::AttributeSpecifierSeq)
        return false;
    for (uint32_t i = 0; i < tree[n].child_count; i++) {
        SyntaxChild c = tree.children(n)[i];
        if (!c.is_token() &&
            tree[c.node()].kind == SyntaxKind::GnuAttributeSpecifier)
            return true;
    }
    return false;
}

bool only_gnu_attributes(const SyntaxTree &tree, NodeIndex n)
{
    if (tree[n].kind == SyntaxKind::GnuAttributeSpecifier)
        return true;
    if (tree[n].kind != SyntaxKind::AttributeSpecifierSeq)
        return false;
    for (uint32_t i = 0; i < tree[n].child_count; i++) {
        SyntaxChild c = tree.children(n)[i];
        if (c.is_token() ||
            tree[c.node()].kind != SyntaxKind::GnuAttributeSpecifier)
            return false;
    }
    return true;
}

} // namespace cplusplus

} // extern "C++"
