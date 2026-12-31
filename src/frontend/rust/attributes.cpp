/*
 * attributes.cpp: what the language's attributes may look like and be on.
 *
 * One row of `rules` for each: its arguments, the places it means something at,
 * those where it is only useless (the lint unused_attributes), and whether a
 * second one is an error.  At every other place it is an error too.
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

/* in the order of the bits */
static constexpr auto place_names =
    std::to_array<const char *>({"crates",
                                 "modules",
                                 "extern crates",
                                 "use statements",
                                 "statics",
                                 "constants",
                                 "functions",
                                 "foreign modules",
                                 "type aliases",
                                 "enums",
                                 "structs",
                                 "unions",
                                 "traits",
                                 "trait aliases",
                                 "inherent impl blocks",
                                 "trait impl blocks",
                                 "macro defs",
                                 "macro calls",
                                 "enum variants",
                                 "struct fields",
                                 "required trait methods",
                                 "provided trait methods",
                                 "associated types",
                                 "associated consts",
                                 "inherent methods",
                                 "trait methods in impl blocks",
                                 "foreign functions",
                                 "foreign statics",
                                 "foreign types",
                                 "function params",
                                 "type parameters",
                                 "lifetime parameters",
                                 "const parameters",
                                 "where predicates",
                                 "statements",
                                 "expressions",
                                 "closures",
                                 "match arms",
                                 "pattern fields"});

enum class ArgumentForm : uint8_t {
    Any,          /* read where the attribute is */
    Word,         /* #[a] */
    Text,         /* #[a = "..."] */
    WordOrText,   /* either */
    List,         /* #[a(...)] */
    Choice,       /* #[a(b)], b one of a few words */
    WordOrChoice, /* either */
    Identifiers,  /* #[a] or #[a(b, c)] */
    Number,       /* #[a(1)] */
    One,          /* ... or another, which is looked at later */
    Names,        /* #[a(b = "...")], b of `choices` */
    Expected,     /* #[a], #[a = "..."] or #[a(expected = "...")] */
};

enum class Repeats : uint8_t { Fine, Warns, Error };

struct AttributeRule {
    std::string_view name;
    ArgumentForm form = ArgumentForm::Any;
    std::string_view choices; /* with a space between them */
    uint64_t allowed = place::Everything, warned = 0;
    Repeats repeats = Repeats::Fine;
    bool is_unsafe = false; /* #[unsafe(a)] */
};

namespace place
{

static constexpr auto rules = std::to_array<AttributeRule>({
    {.name = "allow", .form = ArgumentForm::List},
    {.name = "allow_internal_unsafe",
     .form = ArgumentForm::Word,
     .allowed = Functions | Macros,
     .warned = Arms | Fields},
    {.name = "allow_internal_unstable",
     .form = ArgumentForm::Any,
     .allowed = Functions | Macros,
     .warned = Arms | Fields},
    {.name = "automatically_derived",
     .form = ArgumentForm::Word,
     .allowed = TraitImpls,
     .warned = Everything & ~(Crate | TraitImpls | Predicates),
     .repeats = Repeats::Warns},
    {.name = "cfg", .form = ArgumentForm::List},
    {.name = "cfg_attr", .form = ArgumentForm::List},
    {.name = "cfi_encoding",
     .form = ArgumentForm::Text,
     .allowed = Types | ForeignTypes,
     .warned = Everything & ~(Types | ForeignTypes),
     .repeats = Repeats::Error},
    {.name = "cold",
     .form = ArgumentForm::Word,
     .allowed = Bodies | Closures | ForeignFunctions,
     .warned = Everything & ~(Bodies | Closures | ForeignFunctions),
     .repeats = Repeats::Warns},
    {.name = "collapse_debuginfo",
     .form = ArgumentForm::Choice,
     .choices = "external no yes",
     .allowed = Macros,
     .repeats = Repeats::Error},
    {.name = "compiler_builtins",
     .form = ArgumentForm::Word,
     .allowed = Crate,
     .warned = Everything & ~Crate,
     .repeats = Repeats::Error},
    {.name = "const_continue",
     .form = ArgumentForm::Word,
     .allowed = Expressions,
     .repeats = Repeats::Error},
    {.name = "coroutine",
     .form = ArgumentForm::Word,
     .allowed = Closures,
     .repeats = Repeats::Error},
    {.name = "coverage",
     .form = ArgumentForm::Choice,
     .choices = "off on",
     .allowed =
         Bodies | Closures | Crate | InherentImpls | Modules | TraitImpls,
     .repeats = Repeats::Error},
    {.name = "crate_name",
     .form = ArgumentForm::Text,
     .allowed = Crate,
     .warned = Everything & ~Crate,
     .repeats = Repeats::Warns},
    {.name = "crate_type",
     .form = ArgumentForm::Text,
     .allowed = Crate,
     .warned = Everything & ~Crate},
    {.name = "custom_mir",
     .form = ArgumentForm::Names,
     .choices = "dialect phase",
     .allowed = Functions,
     .repeats = Repeats::Error},
    {.name = "debugger_visualizer",
     .form = ArgumentForm::Names,
     .choices = "natvis_file gdb_script_file",
     .allowed = Crate | Modules},
    {.name = "default_lib_allocator",
     .form = ArgumentForm::Word,
     .allowed = Crate,
     .warned = Everything & ~Crate,
     .repeats = Repeats::Error},
    {.name = "deny", .form = ArgumentForm::List},
    {.name = "deprecated",
     .form = ArgumentForm::Names,
     .choices = "since note suggestion",
     .allowed = Types | ForeignItems | Aliases | AssociatedConstants |
                AssociatedTypes | Constants | Crate | Fields | Functions |
                ImplTypes | ImplConstants | InherentImpls | InherentMethods |
                Macros | Modules | ProvidedMethods | RequiredMethods | Statics |
                Traits | Uses | Variants,
     .warned = Arms | Closures | Expressions | MacroCalls | Statements,
     .repeats = Repeats::Error},
    {.name = "derive", .form = ArgumentForm::List},
    {.name = "expect", .form = ArgumentForm::List},
    {.name = "export_name",
     .form = ArgumentForm::Text,
     .allowed = Bodies | Statics,
     .warned = Loose,
     .repeats = Repeats::Warns,
     .is_unsafe = true},
    {.name = "feature", .form = ArgumentForm::List},
    {.name = "ffi_const",
     .form = ArgumentForm::Word,
     .allowed = ForeignFunctions,
     .repeats = Repeats::Error,
     .is_unsafe = true},
    {.name = "ffi_pure",
     .form = ArgumentForm::Word,
     .allowed = ForeignFunctions,
     .repeats = Repeats::Error,
     .is_unsafe = true},
    {.name = "forbid", .form = ArgumentForm::List},
    {.name = "fundamental",
     .form = ArgumentForm::Word,
     .allowed = Structs | Traits,
     .repeats = Repeats::Error},
    {.name = "ignore",
     .form = ArgumentForm::Any,
     .allowed = Functions,
     .warned = Everything & ~(Functions | Predicates),
     .repeats = Repeats::Warns},
    {.name = "inline",
     .form = ArgumentForm::WordOrChoice,
     .choices = "always never",
     .allowed = Bodies | Closures,
     .warned = Loose | AssociatedConstants | ForeignFunctions | ImplConstants |
               RequiredMethods,
     .repeats = Repeats::Warns},
    {.name = "instruction_set",
     .form = ArgumentForm::List,
     .allowed = Bodies | Closures,
     .warned = Everything & ~(Bodies | Closures)},
    {.name = "lang", .form = ArgumentForm::Text},
    {.name = "link",
     .form = ArgumentForm::Names,
     .choices = "name kind modifiers wasm_import_module import_name_type cfg"},
    {.name = "link_name",
     .form = ArgumentForm::Text,
     .allowed = ForeignFunctions | ForeignStatics,
     .warned = Everything & ~(ForeignFunctions | ForeignStatics),
     .repeats = Repeats::Warns},
    {.name = "link_ordinal",
     .form = ArgumentForm::Number,
     .allowed = ForeignFunctions | ForeignStatics,
     .warned = MacroCalls,
     .repeats = Repeats::Error},
    {.name = "link_section",
     .form = ArgumentForm::Text,
     .allowed = Bodies | Statics,
     .warned = Everything & ~(Bodies | Statics),
     .repeats = Repeats::Warns,
     .is_unsafe = true},
    {.name = "linkage",
     .form = ArgumentForm::Text,
     .choices = "available_externally common extern_weak external internal "
                "linkonce linkonce_odr weak weak_odr",
     .allowed = Bodies | ForeignFunctions | ForeignStatics | Statics,
     .warned = RequiredMethods,
     .repeats = Repeats::Error},
    {.name = "loop_match",
     .form = ArgumentForm::Word,
     .allowed = Expressions,
     .repeats = Repeats::Error},
    {.name = "macro_escape",
     .form = ArgumentForm::Word,
     .allowed = Crate | Crates | Modules,
     .warned = Everything & ~(Crate | Crates | Modules | Predicates),
     .repeats = Repeats::Warns},
    {.name = "macro_export",
     .form = ArgumentForm::Any,
     .allowed = Macros,
     .warned = Everything & ~(Crate | Macros | Predicates),
     .repeats = Repeats::Warns},
    {.name = "macro_use",
     .form = ArgumentForm::Identifiers,
     .allowed = Crate | Crates | Modules,
     .warned = Everything & ~(Crate | Crates | Modules | Predicates),
     .repeats = Repeats::Warns},
    {.name = "marker",
     .form = ArgumentForm::Word,
     .allowed = Traits,
     .warned = Arms | Fields | Macros,
     .repeats = Repeats::Error},
    {.name = "must_not_suspend",
     .form = ArgumentForm::WordOrText,
     .allowed = Types | Traits,
     .repeats = Repeats::Error},
    {.name = "must_use",
     .form = ArgumentForm::WordOrText,
     .allowed = Types | Functions | ForeignFunctions | InherentMethods |
                ProvidedMethods | RequiredMethods | Traits,
     .warned = Everything &
               ~(Types | Functions | ForeignFunctions | InherentMethods |
                 ProvidedMethods | RequiredMethods | Traits | Predicates),
     .repeats = Repeats::Warns},
    {.name = "naked",
     .form = ArgumentForm::Word,
     .allowed = Bodies,
     .warned = MacroCalls,
     .repeats = Repeats::Warns,
     .is_unsafe = true},
    {.name = "needs_allocator",
     .form = ArgumentForm::Word,
     .allowed = Crate,
     .warned = Everything & ~Crate,
     .repeats = Repeats::Error},
    {.name = "needs_panic_runtime",
     .form = ArgumentForm::Word,
     .allowed = Crate,
     .warned = Everything & ~Crate,
     .repeats = Repeats::Error},
    {.name = "no_builtins",
     .form = ArgumentForm::Word,
     .allowed = Crate,
     .warned = Everything & ~Crate,
     .repeats = Repeats::Warns},
    {.name = "no_core",
     .form = ArgumentForm::Word,
     .allowed = Crate,
     .warned = Everything & ~Crate,
     .repeats = Repeats::Error},
    {.name = "no_implicit_prelude",
     .form = ArgumentForm::Word,
     .allowed = Crate | Modules,
     .warned = Everything & ~(Crate | Modules),
     .repeats = Repeats::Warns},
    {.name = "no_link",
     .form = ArgumentForm::Word,
     .allowed = Crates,
     .warned = Arms | Fields | Macros,
     .repeats = Repeats::Warns},
    {.name = "no_main",
     .form = ArgumentForm::Word,
     .allowed = Crate,
     .warned = Everything & ~Crate,
     .repeats = Repeats::Warns},
    {.name = "no_mangle",
     .form = ArgumentForm::Word,
     .allowed = Constants | Functions | ImplMethods | InherentMethods | Statics,
     .warned = Everything & ~(Closures | Constants | Functions | ImplMethods |
                              InherentMethods | Statics),
     .repeats = Repeats::Warns,
     .is_unsafe = true},
    {.name = "no_std",
     .form = ArgumentForm::Word,
     .allowed = Crate,
     .warned = Everything & ~Crate,
     .repeats = Repeats::Warns},
    {.name = "non_exhaustive",
     .form = ArgumentForm::Word,
     .allowed = Enums | Structs | Variants,
     .warned = Loose,
     .repeats = Repeats::Warns},
    {.name = "optimize",
     .form = ArgumentForm::Choice,
     .choices = "none size speed",
     .allowed = Bodies | Closures,
     .repeats = Repeats::Error},
    {.name = "panic_runtime",
     .form = ArgumentForm::Word,
     .allowed = Crate,
     .warned = Everything & ~Crate,
     .repeats = Repeats::Error},
    {.name = "patchable_function_entry",
     .form = ArgumentForm::List,
     .allowed = Functions,
     .repeats = Repeats::Error},
    {.name = "path",
     .form = ArgumentForm::Text,
     .allowed = Modules,
     .warned = Everything & ~(Crate | Modules),
     .repeats = Repeats::Warns},
    {.name = "pin_v2",
     .form = ArgumentForm::Word,
     .allowed = Types,
     .repeats = Repeats::Error},
    {.name = "proc_macro",
     .form = ArgumentForm::Word,
     .allowed = Functions,
     .warned = Crate | MacroCalls,
     .repeats = Repeats::Error},
    {.name = "proc_macro_attribute",
     .form = ArgumentForm::Word,
     .allowed = Functions,
     .warned = Crate | MacroCalls,
     .repeats = Repeats::Error},
    {.name = "proc_macro_derive",
     .form = ArgumentForm::List,
     .allowed = Functions,
     .warned = Crate | MacroCalls,
     .repeats = Repeats::Error},
    {.name = "profiler_runtime",
     .form = ArgumentForm::Word,
     .allowed = Crate,
     .warned = Everything & ~Crate,
     .repeats = Repeats::Error},
    {.name = "recursion_limit",
     .form = ArgumentForm::Text,
     .allowed = Crate,
     .warned = Everything & ~Crate,
     .repeats = Repeats::Warns},
    {.name = "reexport_test_harness_main",
     .form = ArgumentForm::Text,
     .allowed = Crate,
     .warned = Everything & ~Crate},
    {.name = "register_attribute_tool",
     .form = ArgumentForm::List,
     .allowed = Crate,
     .warned = Everything & ~Crate},
    {.name = "register_lint_tool",
     .form = ArgumentForm::List,
     .allowed = Crate,
     .warned = Everything & ~Crate},
    {.name = "register_tool",
     .form = ArgumentForm::List,
     .allowed = Crate,
     .warned = Everything & ~Crate},
    {.name = "repr", .form = ArgumentForm::List},
    {.name = "rustc_abi",
     .form = ArgumentForm::Choice,
     .choices = "assert_eq debug",
     .allowed = Methods | Aliases | ForeignFunctions,
     .repeats = Repeats::Error},
    {.name = "rustc_align",
     .form = ArgumentForm::One,
     .allowed = Methods | ForeignFunctions},
    {.name = "rustc_align_static",
     .form = ArgumentForm::One,
     .allowed = ForeignStatics | Statics},
    {.name = "rustc_allocator",
     .form = ArgumentForm::Any,
     .allowed = Functions | ForeignFunctions},
    {.name = "rustc_always_gca",
     .form = ArgumentForm::Word,
     .allowed = AssociatedConstants,
     .repeats = Repeats::Error},
    {.name = "rustc_allow_const_fn_unstable",
     .form = ArgumentForm::Any,
     .allowed = Bodies},
    {.name = "rustc_allow_incoherent_impl",
     .form = ArgumentForm::Word,
     .allowed = InherentMethods,
     .repeats = Repeats::Error},
    {.name = "rustc_as_ptr",
     .form = ArgumentForm::Word,
     .allowed = Methods,
     .repeats = Repeats::Error},
    {.name = "rustc_builtin_macro",
     .form = ArgumentForm::Any,
     .allowed = Macros,
     .repeats = Repeats::Error},
    {.name = "rustc_coinductive",
     .form = ArgumentForm::Word,
     .allowed = Traits,
     .repeats = Repeats::Error},
    {.name = "rustc_confusables",
     .form = ArgumentForm::List,
     .allowed = InherentMethods},
    {.name = "rustc_conversion_suggestion",
     .form = ArgumentForm::Word,
     .allowed = Methods,
     .repeats = Repeats::Error},
    {.name = "rustc_deallocator",
     .form = ArgumentForm::Any,
     .allowed = Functions | ForeignFunctions},
    {.name = "rustc_deny_explicit_impl",
     .form = ArgumentForm::Word,
     .allowed = Traits,
     .repeats = Repeats::Error},
    {.name = "rustc_deprecated_safe_2024",
     .form = ArgumentForm::List,
     .allowed = Methods},
    {.name = "rustc_diagnostic_item",
     .form = ArgumentForm::Text,
     .allowed = Methods | Aliases | AssociatedConstants | AssociatedTypes |
                Constants | Crate | Enums | ImplTypes | ImplConstants |
                InherentImpls | Macros | Modules | Structs | Traits,
     .repeats = Repeats::Error},
    {.name = "rustc_do_not_const_check",
     .form = ArgumentForm::Any,
     .allowed = Methods},
    {.name = "rustc_doc_primitive",
     .form = ArgumentForm::Text,
     .allowed = Modules,
     .repeats = Repeats::Error},
    {.name = "rustc_comptime",
     .form = ArgumentForm::Word,
     .allowed = Functions | InherentImpls | InherentMethods,
     .repeats = Repeats::Error},
    {.name = "rustc_const_stable",
     .form = ArgumentForm::Names,
     .choices = "feature since",
     .allowed = AssociatedConstants | Constants | Crate | Functions |
                ImplMethods | InherentImpls | InherentMethods |
                ProvidedMethods | Statics | Traits | TraitImpls | Uses},
    {.name = "rustc_const_unstable",
     .form = ArgumentForm::Names,
     .choices = "feature reason issue implied_by soft",
     .allowed = AssociatedConstants | Constants | Crate | Functions |
                ImplMethods | InherentImpls | InherentMethods |
                ProvidedMethods | Statics | Traits | TraitImpls | Uses},
    {.name = "rustc_dump_def_path",
     .form = ArgumentForm::Word,
     .allowed = Bodies | ForeignFunctions | ForeignStatics | InherentImpls,
     .repeats = Repeats::Error},
    {.name = "rustc_dump_inferred_outlives",
     .form = ArgumentForm::Word,
     .allowed = Types | Aliases,
     .repeats = Repeats::Error},
    {.name = "rustc_dump_item_bounds",
     .form = ArgumentForm::Word,
     .allowed = AssociatedTypes | ImplTypes,
     .repeats = Repeats::Error},
    {.name = "rustc_dump_layout",
     .form = ArgumentForm::List,
     .allowed = Types | Aliases},
    {.name = "rustc_dump_predicates",
     .form = ArgumentForm::Word,
     .allowed = Methods | Types | Aliases | AssociatedConstants |
                AssociatedTypes | Constants | ImplTypes | ImplConstants |
                InherentImpls | Traits | TraitAliases | TraitImpls,
     .repeats = Repeats::Error},
    {.name = "rustc_dump_symbol_name",
     .form = ArgumentForm::Word,
     .allowed = Bodies | ForeignFunctions | ForeignStatics | InherentImpls,
     .repeats = Repeats::Error},
    {.name = "rustc_dump_variances",
     .form = ArgumentForm::Word,
     .allowed = Methods | Types,
     .repeats = Repeats::Error},
    {.name = "rustc_dump_vtable",
     .form = ArgumentForm::Word,
     .allowed = Aliases | TraitImpls,
     .repeats = Repeats::Error},
    {.name = "rustc_dyn_incompatible_trait",
     .form = ArgumentForm::Word,
     .allowed = Traits,
     .repeats = Repeats::Error},
    {.name = "rustc_force_inline",
     .form = ArgumentForm::Any,
     .allowed = Functions | InherentMethods,
     .repeats = Repeats::Error},
    {.name = "rustc_has_incoherent_inherent_impls",
     .form = ArgumentForm::Word,
     .allowed = Types | ForeignTypes | Traits,
     .repeats = Repeats::Error},
    {.name = "rustc_inherit_overflow_checks",
     .form = ArgumentForm::Word,
     .allowed = Closures | Functions | ImplMethods | InherentMethods,
     .repeats = Repeats::Error},
    {.name = "rustc_insignificant_dtor",
     .form = ArgumentForm::Any,
     .allowed = Enums | ForeignTypes | Structs},
    {.name = "rustc_intrinsic",
     .form = ArgumentForm::Word,
     .allowed = Functions,
     .repeats = Repeats::Error},
    {.name = "rustc_legacy_const_generics",
     .form = ArgumentForm::List,
     .allowed = Functions,
     .repeats = Repeats::Error},
    {.name = "rustc_lint_opt_ty",
     .form = ArgumentForm::Any,
     .allowed = Structs},
    {.name = "rustc_lint_query_instability",
     .form = ArgumentForm::Word,
     .allowed = Methods,
     .repeats = Repeats::Error},
    {.name = "rustc_macro_transparency",
     .form = ArgumentForm::Text,
     .choices = "opaque semiopaque transparent",
     .allowed = Macros,
     .repeats = Repeats::Error},
    {.name = "rustc_main",
     .form = ArgumentForm::Word,
     .allowed = Functions,
     .repeats = Repeats::Error},
    {.name = "rustc_must_implement_one_of",
     .form = ArgumentForm::List,
     .allowed = Traits,
     .repeats = Repeats::Error},
    {.name = "rustc_never_returns_null_ptr",
     .form = ArgumentForm::Word,
     .allowed = Methods,
     .repeats = Repeats::Error},
    {.name = "rustc_no_implicit_autorefs",
     .form = ArgumentForm::Word,
     .allowed = Methods,
     .repeats = Repeats::Error},
    {.name = "rustc_no_mir_inline",
     .form = ArgumentForm::Word,
     .allowed = Methods,
     .repeats = Repeats::Error},
    {.name = "rustc_nonnull_optimization_guaranteed",
     .form = ArgumentForm::Word,
     .allowed = Structs,
     .repeats = Repeats::Error},
    {.name = "rustc_nounwind",
     .form = ArgumentForm::Word,
     .allowed = Bodies | ForeignFunctions,
     .repeats = Repeats::Error},
    {.name = "rustc_offload_kernel",
     .form = ArgumentForm::Word,
     .allowed = Functions,
     .repeats = Repeats::Error},
    {.name = "rustc_paren_sugar",
     .form = ArgumentForm::Word,
     .allowed = Traits,
     .repeats = Repeats::Error},
    {.name = "rustc_pass_indirectly_in_non_rustic_abis",
     .form = ArgumentForm::Word,
     .allowed = Structs,
     .repeats = Repeats::Error},
    {.name = "rustc_promotable",
     .form = ArgumentForm::Any,
     .allowed = Bodies | AssociatedConstants | Constants | Crate |
                ImplConstants | InherentImpls | Statics | Traits | TraitImpls |
                Uses},
    {.name = "rustc_pub_transparent",
     .form = ArgumentForm::Any,
     .allowed = Types},
    {.name = "rustc_regions",
     .form = ArgumentForm::Word,
     .allowed = Methods,
     .repeats = Repeats::Error},
    {.name = "rustc_reservation_impl",
     .form = ArgumentForm::Text,
     .allowed = TraitImpls,
     .repeats = Repeats::Error},
    {.name = "rustc_scalable_vector",
     .form = ArgumentForm::Any,
     .allowed = Structs,
     .repeats = Repeats::Error},
    {.name = "rustc_should_not_be_called_on_const_items",
     .form = ArgumentForm::Any,
     .allowed = ImplMethods | InherentMethods},
    {.name = "rustc_simd_monomorphize_lane_limit",
     .form = ArgumentForm::Text,
     .allowed = Structs,
     .repeats = Repeats::Error},
    {.name = "rustc_skip_during_method_dispatch",
     .form = ArgumentForm::List,
     .allowed = Traits,
     .repeats = Repeats::Error},
    {.name = "rustc_specialization_trait",
     .form = ArgumentForm::Word,
     .allowed = Traits,
     .repeats = Repeats::Error},
    {.name = "rustc_std_internal_symbol",
     .form = ArgumentForm::Word,
     .allowed = Functions | ForeignFunctions | ForeignStatics | Statics,
     .repeats = Repeats::Error},
    {.name = "rustc_strict_coherence",
     .form = ArgumentForm::Word,
     .allowed = Types | ForeignTypes | Traits,
     .repeats = Repeats::Error},
    {.name = "rustc_test_marker",
     .form = ArgumentForm::Any,
     .allowed = Constants | Functions | Statics},
    {.name = "rustc_trivial_field_reads",
     .form = ArgumentForm::Word,
     .allowed = Traits,
     .repeats = Repeats::Error},
    {.name = "rustc_allow_lifetime_dependent_specialization",
     .form = ArgumentForm::Word,
     .allowed = Traits,
     .repeats = Repeats::Error,
     .is_unsafe = true},
    {.name = "rustc_unchecked_type_alias",
     .form = ArgumentForm::Word,
     .allowed = Aliases,
     .repeats = Repeats::Error},
    {.name = "sanitize", .form = ArgumentForm::List, .repeats = Repeats::Error},
    {.name = "should_panic",
     .form = ArgumentForm::Expected,
     .allowed = Functions,
     .warned = Everything & ~(Functions | Predicates),
     .repeats = Repeats::Warns},
    {.name = "stable", .form = ArgumentForm::Names, .choices = "feature since"},
    {.name = "target_feature",
     .form = ArgumentForm::Names,
     .choices = "enable",
     .allowed = Bodies,
     .warned = Loose | Statements},
    {.name = "test_runner",
     .form = ArgumentForm::List,
     .allowed = Crate,
     .warned = Everything & ~Crate},
    {.name = "thread_local",
     .form = ArgumentForm::Word,
     .allowed = ForeignStatics | Statics,
     .repeats = Repeats::Error},
    {.name = "track_caller",
     .form = ArgumentForm::Word,
     .allowed = Methods | Closures | ForeignFunctions,
     .warned = Loose,
     .repeats = Repeats::Warns},
    {.name = "type_length_limit",
     .form = ArgumentForm::Text,
     .allowed = Crate,
     .warned = Everything & ~Crate,
     .repeats = Repeats::Warns},
    {.name = "unstable",
     .form = ArgumentForm::Names,
     .choices = "feature reason issue implied_by soft"},
    {.name = "unstable_feature_bound",
     .form = ArgumentForm::Any,
     .allowed = Functions | Traits | TraitImpls},
    {.name = "used",
     .form = ArgumentForm::WordOrChoice,
     .choices = "compiler linker",
     .allowed = Statics,
     .warned = MacroCalls,
     .repeats = Repeats::Warns},
    {.name = "warn", .form = ArgumentForm::List},
    {.name = "windows_subsystem",
     .form = ArgumentForm::Text,
     .choices = "console windows",
     .allowed = Crate,
     .warned = Everything & ~Crate,
     .repeats = Repeats::Warns},
});

} // namespace place

static const AttributeRule *rule_of(const Unit &unit, Name name)
{
    const std::string_view text(unit.text_of(name),
                                static_cast<size_t>(unit.length_of(name)));
    for (const AttributeRule &rule : place::rules)
        if (rule.name == text)
            return &rule;
    return nullptr;
}

/* what is wrong with the arguments here: an error's code; null: nothing */
const char *Parser::ill_formed(const AttributeRule &rule) const
{
    const bool is_list = at(TokenKind::LeftParenthesis);
    const bool is_value = at(TokenKind::Equal);
    const bool is_word = !is_list && !is_value;
    const TokenKind value = ahead(1).kind;
    const bool is_text =
        is_value && value != TokenKind::Integer && value != TokenKind::Float &&
        value != TokenKind::Character && value != TokenKind::True &&
        value != TokenKind::False && value != TokenKind::ByteString;
    bool is_right = true;
    switch (rule.form) {
    case ArgumentForm::Any:
        break;
    case ArgumentForm::Word:
        if (!is_word)
            return "E0565";
        break;
    case ArgumentForm::Text:
        is_right = is_text;
        if (value == TokenKind::String && !rule.choices.empty())
            is_right = is_choice(rule.choices, Unit::string_of(ahead(1)));
        break;
    case ArgumentForm::WordOrText:
        is_right = is_word || is_text;
        break;
    case ArgumentForm::List:
        is_right = is_list;
        break;
    case ArgumentForm::WordOrChoice:
    case ArgumentForm::Choice: {
        if (is_word && rule.form == ArgumentForm::WordOrChoice)
            break;
        if (!is_list)
            return "E0539";
        const uint32_t end = closing(position);
        /* (a comma may end them) */
        const bool is_one =
            end == position + 2 ||
            (end == position + 3 && ahead(2).kind == TokenKind::Comma);
        if (!is_one)
            return "E0805";
        is_right = ahead(1).kind == TokenKind::Identifier &&
                   is_choice(rule.choices, unit.text_at(ahead(1)));
        break;
    }
    case ArgumentForm::Identifiers: {
        if (is_value)
            return "E0539";
        uint32_t end = position;
        if (is_list)
            end = closing(position);
        for (uint32_t n = position + 1; n < end; n += 2) {
            const TokenKind behind = tokens[n + 1].kind;
            if (behind == TokenKind::Equal ||
                behind == TokenKind::LeftParenthesis)
                return "E0565";
            if (tokens[n].kind != TokenKind::Identifier ||
                behind == TokenKind::PathSeparator)
                return "E0539";
        }
        break;
    }
    case ArgumentForm::Number:
    case ArgumentForm::One: {
        if (!is_list)
            return "E0539";
        /* (a macro's fragment is a group) */
        if (closing(position) != position + 2 &&
            value != TokenKind::OpenGroup && value != TokenKind::Minus)
            return "E0805";
        is_right =
            value == TokenKind::Integer || rule.form == ArgumentForm::One;
        break;
    }
    case ArgumentForm::Expected: {
        if (!is_list) {
            is_right = is_word || value == TokenKind::String;
            break;
        }
        const uint32_t end = closing(position);
        is_right = at_word_token(1, "expected") &&
                   ahead(2).kind == TokenKind::Equal &&
                   ahead(3).kind == TokenKind::String;
        const bool is_one =
            end == position + 4 ||
            (end == position + 5 && ahead(4).kind == TokenKind::Comma);
        if (is_right && !is_one)
            return "E0805";
        break;
    }
    case ArgumentForm::Names:
        /* (deprecated: also alone, or with only its note) */
        if (is_choice(rule.choices, "note") &&
            (is_word || (is_value && is_text)))
            break;
        return ill_formed_names(rule.choices);
    }
    if (is_right)
        return nullptr;
    return "E0539";
}

/* those that there is no rule for */
static constexpr auto unruled = std::to_array<std::string_view>(
    {"eii", "eii_declaration", "unsafe_eii", "cfg_accessible", "cfg_eval",
     "alloc_error_handler", "autodiff_forward", "autodiff_reverse",
     "move_size_limit", "panic_handler", "bench", "test", "test_case",
     "global_allocator", "type_const", "rustc_on_unimplemented"});

/* whether the language has it, and not only this compiler does not know it */
bool Parser::is_known_attribute(std::string_view name)
{
    for (const AttributeRule &rule : place::rules)
        if (rule.name == name)
            return true;
    for (const std::string_view other : unruled)
        if (other == name)
            return true;
    return name.starts_with("rustc_");
}

/* at the arguments of the attribute `name`.  false: they are not to be read */
bool Parser::check_attribute(Attributes &given, Location at, Name name,
                             bool is_wrapped)
{
    if (scope->in_core || unit.is_in_core(at) || matching || failed)
        return true;
    const AttributeRule *rule = rule_of(unit, name);
    const int length = unit.length_of(name);
    const std::string_view text(unit.text_of(name),
                                static_cast<size_t>(length));
    const TokenKind first = ahead(1).kind;
    if (this->at(TokenKind::LeftParenthesis) &&
        (first == TokenKind::RightParenthesis ||
         (at_word_token(1, "reason") && ahead(2).kind == TokenKind::Equal)) &&
        (text == "allow" || text == "expect" || text == "warn" ||
         text == "deny" || text == "forbid" || text == "feature" ||
         text == "repr" || text == "target_feature"))
        unit.lint(Lint::UnusedAttributes, at, "unused attribute");
    if (is_wrapped && (!rule || !rule->is_unsafe))
        refuse(at, nullptr,
               unit.joined("`", text, "` is not an unsafe attribute"));
    if (!check_value()) {
        skip_attribute_arguments();
        return false;
    }
    uint32_t end = position;
    if (this->at(TokenKind::LeftParenthesis))
        end = closing(position);
    else if (this->at(TokenKind::Equal))
        end = position + 2;
    /* (a macro's may have any) */
    const bool is_known = is_known_attribute(text);
    for (uint32_t n = position; is_known && n < end; n++)
        if ((tokens[n].kind == TokenKind::Integer ||
             tokens[n].kind == TokenKind::Float) &&
            tokens[n].suffix)
            refuse(tokens[n].at, nullptr,
                   "suffixed literals are not allowed in attributes");
    /* #[allow(two-words)] */
    const bool is_levels = text == "allow" || text == "expect" ||
                           text == "warn" || text == "deny" || text == "forbid";
    for (uint32_t n = position + 1; is_levels && n < end; n++) {
        const TokenKind behind = tokens[n + 1].kind;
        if (tokens[n].kind != TokenKind::Identifier ||
            behind == TokenKind::Comma || behind == TokenKind::Equal ||
            behind == TokenKind::PathSeparator ||
            behind == TokenKind::LeftParenthesis ||
            behind == TokenKind::RightParenthesis)
            continue;
        refuse(tokens[n + 1].at, nullptr,
               unit.joined("expected one of `(`, `,`, `::`, or `=`, found `",
                           token_spelling(behind), "`"));
        skip_attribute_arguments();
        return false;
    }
    if (!rule)
        return true;
    /* (what is written is `#![` before it) */
    check_text(text, !scope->parent && position >= 3 &&
                         tokens[position - 3].kind == TokenKind::Not);
    const bool is_new = text.starts_with("ffi_") || text == "naked";
    if (!is_wrapped && rule->is_unsafe && !is_new &&
        unit.edition_at(at, *scope) < 2024)
        unit.lint(Lint::UnsafeAttributes, at,
                  "unsafe attribute used without unsafe");
    if (!is_wrapped && rule->is_unsafe &&
        (is_new || unit.edition_at(at, *scope) >= 2024))
        refuse(at, nullptr, "unsafe attribute used without unsafe");
    Name argument = ahead(1).name;
    if (text == "linkage" && first == TokenKind::String)
        argument = unit.intern(Unit::string_of(ahead(1)));
    given.uses = with_use(
        given.uses, {.rule = rule,
                     .at = at,
                     .argument = argument,
                     .is_inner = position >= 3 &&
                                 tokens[position - 3].kind == TokenKind::Not});
    const char *code = ill_formed(*rule);
    if (!code && text == "link")
        check_link(at);
    if (!code)
        return true;
    given.has_bad_path = given.has_bad_path || text == "path";
    /* (rustc reads these before the others, and gives them no code) */
    for (const std::string_view early :
         {"path", "derive", "allow", "expect", "warn", "deny", "forbid"})
        if (text == early)
            code = nullptr;
    /* (one crate's old mistake is only a lint) */
    if (text == "link" && this->at(TokenKind::Equal) &&
        Unit::string_of(ahead(1)) == "dl")
        unit.lint(Lint::IllFormedAttributes, at,
                  "valid forms for the attribute are `#[link(...)]`");
    else if (text == "inline" && this->at(TokenKind::Equal))
        unit.lint(Lint::IllFormedAttributes, at,
                  "valid forms for the attribute are `#[inline(always)]`, "
                  "`#[inline(never)]`, and `#[inline]`");
    else if (text == "path") /* (which file it is of is not known then) */
        unit.error(at, nullptr, "malformed `path` attribute input");
    else
        refuse(at, code, unit.joined("malformed `", text, "` attribute input"));
    skip_attribute_arguments();
    return false;
}

List<AttributeUse> Parser::with_use(List<AttributeUse> before,
                                    AttributeUse last)
{
    OwnedArray<AttributeUse> all;
    for (const AttributeUse &one : before)
        all.push_back(one);
    all.push_back(last);
    return unit.pool.list(all);
}

/* ---- places ---- */

/* the item from the token here on, which is one of `around` */
uint64_t Parser::place_of_item(Around around) const
{
    uint32_t n = 0;
    for (;; n++) {
        const TokenKind kind = ahead(n).kind;
        const TokenKind after = ahead(n + 1).kind;
        switch (kind) {
        case TokenKind::Pub:
            if (after == TokenKind::LeftParenthesis)
                n = closing(position + n + 1) - position;
            continue;
        case TokenKind::OpenGroup:
        case TokenKind::CloseGroup:
        case TokenKind::Unsafe:
        case TokenKind::Async:
        case TokenKind::String:
            continue;
        case TokenKind::Const:
            if (after == TokenKind::Fn || after == TokenKind::Unsafe ||
                after == TokenKind::Extern || after == TokenKind::Async ||
                after == TokenKind::Trait || after == TokenKind::Impl)
                continue;
            if (around == Around::Module || around == Around::Block)
                return place::Constants;
            return place::AssociatedConstants;
        case TokenKind::Extern:
            if (after == TokenKind::Crate)
                return place::Crates;
            if (after == TokenKind::LeftBrace ||
                (after == TokenKind::String &&
                 ahead(n + 2).kind == TokenKind::LeftBrace))
                return place::ForeignModules;
            continue;
        case TokenKind::Fn:
            return place_of_function(around, position + n);
        case TokenKind::Struct:
            return place::Structs;
        case TokenKind::Enum:
            return place::Enums;
        case TokenKind::Mod:
            return place::Modules;
        case TokenKind::Use:
            return place::Uses;
        case TokenKind::Static:
            if (around == Around::Foreign)
                return place::ForeignStatics;
            return place::Statics;
        case TokenKind::Type:
            if (around == Around::Foreign)
                return place::ForeignTypes;
            if (around == Around::Module || around == Around::Block)
                return place::Aliases;
            return place::AssociatedTypes;
        case TokenKind::Trait:
            for (uint32_t k = n + 2, within = 0;; k++) {
                const TokenKind one = ahead(k).kind;
                if (one == TokenKind::Less)
                    within++;
                else if (one == TokenKind::Greater && within)
                    within--;
                else if (one == TokenKind::Equal && !within)
                    return place::TraitAliases;
                else if (one == TokenKind::LeftBrace || one == TokenKind::End)
                    return place::Traits;
            }
        case TokenKind::Impl:
            for (uint32_t k = n + 1;; k++) {
                const TokenKind one = ahead(k).kind;
                /* (for<'a> is a binder) */
                if (one == TokenKind::For &&
                    ahead(k + 1).kind != TokenKind::Less)
                    return place::TraitImpls;
                if (one == TokenKind::LeftBrace || one == TokenKind::End)
                    return place::InherentImpls;
            }
        case TokenKind::Identifier:
            break;
        default:
            return 0;
        }
        if (at_word_token(n, "macro_rules") || at_word_token(n, "macro"))
            return place::Macros;
        if (at_word_token(n, "union"))
            return place::Unions;
        if (!at_word_token(n, "default") && !at_word_token(n, "auto") &&
            !at_word_token(n, "safe") && !at_word_token(n, "gen"))
            return 0;
    }
}

/* first: its `fn` */
uint64_t Parser::place_of_function(Around around, uint32_t first) const
{
    switch (around) {
    case Around::Foreign:
        return place::ForeignFunctions;
    case Around::InherentImpl:
        return place::InherentMethods;
    case Around::TraitImpl:
        return place::ImplMethods;
    case Around::Trait:
        break;
    default:
        return place::Functions;
    }
    for (uint32_t k = first; tokens[k].kind != TokenKind::End; k++) {
        if (tokens[k].kind == TokenKind::LeftBrace)
            return place::ProvidedMethods;
        if (tokens[k].kind == TokenKind::Semicolon)
            break;
        if (opens(tokens[k].kind))
            k = closing(k);
    }
    return place::RequiredMethods;
}

/* what the attributes before the token here are on; 0: not known */
uint64_t Parser::place_here(Around around) const
{
    switch (around) {
    case Around::Unsaid:
        return 0;
    case Around::Crate:
        return place::Crate;
    case Around::InnerModule:
        return place::Modules;
    case Around::Field:
        return place::Fields;
    case Around::Variant:
        return place::Variants;
    case Around::Parameter:
        return place::Parameters;
    case Around::Predicate:
        return place::Predicates;
    case Around::Arm:
        return place::Arms;
    case Around::PatternField:
        return place::PatternFields;
    case Around::Generic:
        if (at(TokenKind::Lifetime))
            return place::LifetimeParameters;
        if (at(TokenKind::Const))
            return place::ConstantParameters;
        return place::TypeParameters;
    case Around::Block:
    case Around::Expression:
        break;
    default:
        if (at_macro_call())
            return place::MacroCalls;
        return place_of_item(around);
    }
    if (around == Around::Block && at_item())
        return place_of_item(around);
    if (at(TokenKind::Let))
        return place::Statements;
    if (at_macro_call())
        return place::MacroCalls;
    if (at(TokenKind::LeftParenthesis)) {
        /* ((|| 1) is one, and else it is not looked into) */
        if (ahead(1).kind == TokenKind::OrOr &&
            tokens[closing(position) + 1].kind == TokenKind::Semicolon)
            return place::Closures;
        return 0;
    }
    if ((at(TokenKind::Async) || at_word("gen")) &&
        ahead(1).kind != TokenKind::Fn)
        return place::Closures;
    uint32_t n = 0;
    while (ahead(n).kind == TokenKind::Static ||
           ahead(n).kind == TokenKind::Async ||
           ahead(n).kind == TokenKind::Move)
        n++;
    if (ahead(n).kind == TokenKind::Or || ahead(n).kind == TokenKind::OrOr ||
        at_closure_binder())
        return place::Closures;
    return place::Expressions;
}

void Parser::check_places(const Attributes &given, uint64_t where)
{
    /* (nothing is said of the arguments and the number of those that a
       macro's call has: they are on nothing) */
    const bool is_on_call = where == place::MacroCalls;
    if (given.unknown_feature_at.at && !is_on_call)
        refuse(given.unknown_feature_at, nullptr,
               unit.joined("the feature named `", given.unknown_feature,
                           "` is not valid for this target"));
    if (!where || given.is_left_out || matching || failed)
        return;
    if (!given.docs.empty())
        check_docs(given.docs, where);
    uint32_t number = 0;
    while (where >> number != 1)
        number++;
    for (const AttributeUse &use : given.uses) {
        const AttributeRule &rule = *use.rule;
        const int length = static_cast<int>(rule.name.size());
        bool is_second = false;
        for (const AttributeUse &before : given.uses) {
            if (&before == &use)
                break;
            /* (used(compiler) and used(linker) are two, and used is the
               second) */
            const bool is_other = rule.name == "used" &&
                                  unit.is_named(before.argument, "compiler") !=
                                      unit.is_named(use.argument, "compiler");
            is_second = is_second || (before.rule == &rule && !is_other);
        }
        if (is_second && rule.repeats == Repeats::Error && !is_on_call)
            refuse(use.at, nullptr,
                   unit.joined("multiple `", rule.name, "` attributes"));
        else if (is_second && rule.repeats == Repeats::Warns)
            unit.lint(Lint::UnusedAttributes, use.at, "unused attribute");
        if (rule.name == "repr" && where != place::Crate)
            check_hints(given.hints, where == place::Structs,
                        where == place::Enums, where == place::Unions);
        constexpr uint64_t parts =
            place::Arms | place::Fields | place::Variants | place::Parameters |
            place::TypeParameters | place::LifetimeParameters |
            place::ConstantParameters | place::Predicates |
            place::PatternFields;
        if (rule.name == "derive" && (where & parts))
            refuse(use.at, nullptr,
                   "expected non-macro attribute, found attribute macro "
                   "`derive`");
        else if (where == place::Crate &&
                 (rule.name == "derive" || rule.name == "repr"))
            refuse(use.at, nullptr,
                   unit.joined("`", rule.name,
                               "` attribute cannot be used at crate level"));
        else if (rule.name == "derive" && !(where & place::Types))
            refuse(use.at, "E0774",
                   "`derive` may only be applied to `struct`s, `enum`s and "
                   "`union`s");
        if (where == place::Parameters &&
            !is_choice("cfg cfg_attr allow deny expect "
                       "forbid warn derive splat",
                       rule.name))
            refuse(use.at, nullptr,
                   "allow, cfg, cfg_attr, deny, expect, forbid, and warn are "
                   "the only allowed built-in attributes in function "
                   "parameters");
        if (rule.name.starts_with("proc_macro") && where == place::Functions &&
            !unit.is_macros)
            refuse(use.at, nullptr,
                   unit.joined("the `#[", rule.name,
                               "]` attribute is only usable with crates of the "
                               "`proc-macro` crate type"));
        if (rule.name == "no_mangle" && where == place::Constants)
            unit.lint(Lint::NoMangleConstants, current.at,
                      "const items should never be `#[no_mangle]`");
        if (rule.name == "macro_export" && where == place::Macros &&
            !at_word("macro_rules"))
            unit.lint(Lint::UnusedAttributes, use.at,
                      "`#[macro_export]` has no effect on declarative macro "
                      "definitions");
        if (rule.name == "inline" && (where & place::Bodies))
            for (const AttributeUse &other : given.uses)
                if (other.rule->name == "no_mangle" ||
                    other.rule->name == "export_name" ||
                    (other.rule->name == "linkage" &&
                     !unit.is_named(other.argument, "internal")))
                    unit.lint(Lint::UnusedAttributes, use.at,
                              "`#[inline]` is ignored on externally exported "
                              "functions");
        const std::string_view argument = unit.written(use.argument);
        if (where != place::Crate &&
            is_choice("allow deny expect forbid warn", rule.name) &&
            is_choice("uncommon_codepoints confusable_idents non_ascii_idents "
                      "mixed_script_confusables unused_crate_dependencies "
                      "text_direction_codepoint_in_comment",
                      argument))
            unit.lint(Lint::UnusedAttributes, use.at,
                      "%.*s(%.*s) is ignored unless specified at crate level",
                      length, rule.name.data(),
                      static_cast<int>(argument.size()), argument.data());
        if (rule.allowed & where)
            continue;
        if ((rule.warned & where) && rule.allowed == place::Crate &&
            use.is_inner)
            unit.lint(Lint::UnusedAttributes, use.at,
                      "the `#![%.*s]` attribute can only be used at the crate "
                      "root",
                      length, rule.name.data());
        else if ((rule.warned & where) && rule.allowed == place::Crate)
            unit.lint(Lint::UnusedAttributes, use.at,
                      "crate-level attribute should be an inner attribute: "
                      "add an exclamation mark: `#![%.*s]`",
                      length, rule.name.data());
        else if (rule.warned & where)
            unit.lint(Lint::UnusedAttributes, use.at,
                      "`#[%.*s]` attribute cannot be used on %s", length,
                      rule.name.data(), place_names[number]);
        else if (rule.name == "deprecated" && where == place::TraitImpls)
            unit.lint(Lint::UselessDeprecated, use.at,
                      "`#[deprecated]` attribute cannot be used on %s",
                      place_names[number]);
        else
            refuse(use.at, nullptr,
                   unit.joined(unit.joined("`#[", rule.name,
                                           "]` attribute cannot be used on "),
                               place_names[number], ""));
    }
}

/* the lint unsafe_code: the attributes that give what is declared a symbol or
   a place of its own */
void Parser::check_symbols(const Attributes &given, const char *what)
{
    for (const AttributeUse &use : given.uses) {
        const std::string_view name = use.rule->name;
        const auto length = static_cast<int>(name.size());
        if (name == "no_mangle")
            unit.lint(Lint::UnsafeCode, use.at,
                      "declaration of a `no_mangle` %s", what);
        else if (name == "export_name" || name == "link_section")
            unit.lint(Lint::UnsafeCode, use.at,
                      "declaration of a %s with `%.*s`", what, length,
                      name.data());
    }
}

} // namespace rust

} // extern "C++"
