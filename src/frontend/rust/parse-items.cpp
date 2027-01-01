/*
 * parse-items.cpp: the parser's items, their attributes and generics
 * (reference.items, .attributes).
 */
module;

#include <algorithm>
#include <array>
#include <optional>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include <utility>

#include "frontend/rust/conditions.h"

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

struct IntrinsicRow {
    const char *name;
    Intrinsic is;
};
static constexpr auto intrinsic_names = std::to_array<IntrinsicRow>({
    {.name = "__wrapping_add", .is = Intrinsic::WrappingAdd},
    {.name = "__wrapping_sub", .is = Intrinsic::WrappingSubtract},
    {.name = "__wrapping_mul", .is = Intrinsic::WrappingMultiply},
    {.name = "__add_overflows", .is = Intrinsic::AddOverflows},
    {.name = "__sub_overflows", .is = Intrinsic::SubtractOverflows},
    {.name = "__mul_overflows", .is = Intrinsic::MultiplyOverflows},
    {.name = "__count_ones", .is = Intrinsic::CountOnes},
    {.name = "__leading_zeros", .is = Intrinsic::LeadingZeros},
    {.name = "__trailing_zeros", .is = Intrinsic::TrailingZeros},
    {.name = "__sqrt", .is = Intrinsic::SquareRoot},
    {.name = "__size_of", .is = Intrinsic::SizeOf},
    {.name = "__align_of", .is = Intrinsic::AlignOf},
    {.name = "__length", .is = Intrinsic::Length},
    {.name = "__data", .is = Intrinsic::Data},
    {.name = "__make_slice", .is = Intrinsic::MakeSlice},
    {.name = "__transmute", .is = Intrinsic::Transmute},
    {.name = "__offset", .is = Intrinsic::Offset},
    {.name = "__read", .is = Intrinsic::Load},
    {.name = "__write", .is = Intrinsic::Store},
    {.name = "__equal_parts", .is = Intrinsic::EqualParts},
    {.name = "__variant", .is = Intrinsic::Discriminant},
    {.name = "__compare_parts", .is = Intrinsic::CompareParts},
    {.name = "__order_parts", .is = Intrinsic::OrderParts},
    {.name = "__clone_parts", .is = Intrinsic::CloneParts},
    {.name = "__format_parts", .is = Intrinsic::FormatParts},
    {.name = "__asm", .is = Intrinsic::Assembly},
    {.name = "__asm_only", .is = Intrinsic::Assembly},
    {.name = "__asm_never", .is = Intrinsic::Assembly},
    {.name = "__location", .is = Intrinsic::CallerLocation},
    {.name = "__splat", .is = Intrinsic::Splat},
    {.name = "__load_unaligned", .is = Intrinsic::LoadUnaligned},
    {.name = "__store_unaligned", .is = Intrinsic::StoreUnaligned},
    /* core's own (intrinsics.rs) */
    {.name = "size_of", .is = Intrinsic::SizeOf},
    {.name = "min_align_of", .is = Intrinsic::AlignOf},
    {.name = "align_of", .is = Intrinsic::AlignOf},
    {.name = "pref_align_of", .is = Intrinsic::AlignOf},
    {.name = "size_of_val", .is = Intrinsic::SizeOfValue},
    {.name = "min_align_of_val", .is = Intrinsic::AlignOfValue},
    {.name = "align_of_val", .is = Intrinsic::AlignOfValue},
    {.name = "vtable_size", .is = Intrinsic::TableSize},
    {.name = "vtable_align", .is = Intrinsic::TableAlign},
    {.name = "ptr_metadata", .is = Intrinsic::Metadata},
    {.name = "aggregate_raw_ptr", .is = Intrinsic::JoinPointer},
    {.name = "slice_get_unchecked", .is = Intrinsic::ElementPointer},
    {.name = "const_eval_select", .is = Intrinsic::Select},
    {.name = "compare_bytes", .is = Intrinsic::CompareBytes},
    {.name = "raw_eq", .is = Intrinsic::BytesEqual},
    {.name = "three_way_compare", .is = Intrinsic::ThreeWay},
    {.name = "catch_unwind", .is = Intrinsic::CatchUnwind},
    {.name = "__the_allocator", .is = Intrinsic::TheAllocator},
    {.name = "__start_list", .is = Intrinsic::StartList},
    {.name = "field_offset", .is = Intrinsic::FieldOffset},
    {.name = "va_arg", .is = Intrinsic::NextArgument},
    {.name = "caller_location", .is = Intrinsic::CallerLocation},
    {.name = "ub_checks", .is = Intrinsic::ChecksOn},
    {.name = "overflow_checks", .is = Intrinsic::ChecksOverflow},
    {.name = "needs_drop", .is = Intrinsic::NeedsDrop},
    {.name = "type_id", .is = Intrinsic::TypeNumber},
    {.name = "type_name", .is = Intrinsic::TypeName},
    {.name = "write_box_via_move", .is = Intrinsic::StoreInBox},
    {.name = "transmute", .is = Intrinsic::Transmute},
    {.name = "transmute_unchecked", .is = Intrinsic::Reinterpret},
    {.name = "offset", .is = Intrinsic::Offset},
    {.name = "arith_offset", .is = Intrinsic::Offset},
    {.name = "ptr_offset_from", .is = Intrinsic::Distance},
    {.name = "ptr_offset_from_unsigned", .is = Intrinsic::Distance},
    {.name = "ptr_guaranteed_eq", .is = Intrinsic::PointersEqual},
    {.name = "ptr_guaranteed_ne", .is = Intrinsic::PointersDiffer},
    {.name = "copy", .is = Intrinsic::Move},
    {.name = "copy_nonoverlapping", .is = Intrinsic::Move},
    {.name = "write_bytes", .is = Intrinsic::Fill},
    {.name = "volatile_load", .is = Intrinsic::LoadVolatile},
    {.name = "volatile_store", .is = Intrinsic::StoreVolatile},
    {.name = "unaligned_volatile_load", .is = Intrinsic::LoadVolatileUnaligned},
    {.name = "unaligned_volatile_store",
     .is = Intrinsic::StoreVolatileUnaligned},
    {.name = "volatile_copy_memory", .is = Intrinsic::MoveTo},
    {.name = "volatile_copy_nonoverlapping_memory", .is = Intrinsic::MoveTo},
    {.name = "volatile_set_memory", .is = Intrinsic::Fill},
    {.name = "variant_count", .is = Intrinsic::VariantCount},
    {.name = "read_via_copy", .is = Intrinsic::Load},
    {.name = "write_via_move", .is = Intrinsic::Store},
    {.name = "move_val_init", .is = Intrinsic::Store},
    {.name = "wrapping_add", .is = Intrinsic::WrappingAdd},
    {.name = "wrapping_sub", .is = Intrinsic::WrappingSubtract},
    {.name = "wrapping_mul", .is = Intrinsic::WrappingMultiply},
    {.name = "unchecked_add", .is = Intrinsic::WrappingAdd},
    {.name = "unchecked_sub", .is = Intrinsic::WrappingSubtract},
    {.name = "unchecked_mul", .is = Intrinsic::WrappingMultiply},
    {.name = "cttz_nonzero", .is = Intrinsic::FirstOne},
    {.name = "add_with_overflow", .is = Intrinsic::AddOverflows},
    {.name = "sub_with_overflow", .is = Intrinsic::SubtractOverflows},
    {.name = "mul_with_overflow", .is = Intrinsic::MultiplyOverflows},
    {.name = "ctpop", .is = Intrinsic::CountOnes},
    {.name = "ctlz", .is = Intrinsic::LeadingZeros},
    {.name = "ctlz_nonzero", .is = Intrinsic::LeadingZeros},
    {.name = "cttz", .is = Intrinsic::TrailingZeros},
    {.name = "exact_div", .is = Intrinsic::Divide},
    {.name = "unchecked_div", .is = Intrinsic::Divide},
    {.name = "unchecked_rem", .is = Intrinsic::Remainder},
    {.name = "unchecked_shl", .is = Intrinsic::ShiftLeft},
    {.name = "unchecked_shr", .is = Intrinsic::ShiftRight},
    {.name = "float_to_int_unchecked", .is = Intrinsic::Convert},
    {.name = "bswap", .is = Intrinsic::SwapBytes},
    {.name = "bitreverse", .is = Intrinsic::ReverseBits},
    {.name = "rotate_left", .is = Intrinsic::RotateLeft},
    {.name = "rotate_right", .is = Intrinsic::RotateRight},
    {.name = "saturating_add", .is = Intrinsic::SaturatingAdd},
    {.name = "saturating_sub", .is = Intrinsic::SaturatingSubtract},
    {.name = "minnumf32", .is = Intrinsic::Lesser},
    {.name = "minnumf64", .is = Intrinsic::Lesser},
    {.name = "maxnumf32", .is = Intrinsic::Greater},
    {.name = "maxnumf64", .is = Intrinsic::Greater},
    {.name = "forget", .is = Intrinsic::Nothing},
    {.name = "fabs", .is = Intrinsic::Absolute},
    /* (that the order may be another is not used) */
    {.name = "fadd_fast", .is = Intrinsic::WrappingAdd},
    {.name = "fsub_fast", .is = Intrinsic::WrappingSubtract},
    {.name = "fmul_fast", .is = Intrinsic::WrappingMultiply},
    {.name = "fdiv_fast", .is = Intrinsic::Divide},
    {.name = "frem_fast", .is = Intrinsic::Remainder},
    {.name = "fadd_algebraic", .is = Intrinsic::WrappingAdd},
    {.name = "fsub_algebraic", .is = Intrinsic::WrappingSubtract},
    {.name = "fmul_algebraic", .is = Intrinsic::WrappingMultiply},
    {.name = "fdiv_algebraic", .is = Intrinsic::Divide},
    {.name = "frem_algebraic", .is = Intrinsic::Remainder},
    {.name = "sqrtf16", .is = Intrinsic::SquareRoot},
    {.name = "sqrtf32", .is = Intrinsic::SquareRoot},
    {.name = "sqrtf64", .is = Intrinsic::SquareRoot},
    {.name = "sqrt", .is = Intrinsic::SquareRoot},
    {.name = "floor", .is = Intrinsic::OfFloat},
    {.name = "ceil", .is = Intrinsic::OfFloat},
    {.name = "trunc", .is = Intrinsic::OfFloat},
    {.name = "round", .is = Intrinsic::OfFloat},
    {.name = "round_ties_even", .is = Intrinsic::OfFloat},
    {.name = "fma", .is = Intrinsic::OfFloat},
    {.name = "fmuladd", .is = Intrinsic::OfFloat},
    {.name = "sin", .is = Intrinsic::OfFloat},
    {.name = "cos", .is = Intrinsic::OfFloat},
    {.name = "exp", .is = Intrinsic::OfFloat},
    {.name = "exp2", .is = Intrinsic::OfFloat},
    {.name = "log", .is = Intrinsic::OfFloat},
    {.name = "log2", .is = Intrinsic::OfFloat},
    {.name = "log10", .is = Intrinsic::OfFloat},
    {.name = "powf", .is = Intrinsic::OfFloat},
    {.name = "powi", .is = Intrinsic::OfFloat},
    {.name = "discriminant_value", .is = Intrinsic::Discriminant},
    {.name = "assume", .is = Intrinsic::Nothing},
    {.name = "assert_inhabited", .is = Intrinsic::AssertInhabited},
    {.name = "assert_zero_valid", .is = Intrinsic::AssertZeroValid},
    {.name = "assert_uninit_valid", .is = Intrinsic::AssertInhabited},
    {.name = "assert_mem_uninitialized_valid",
     .is = Intrinsic::AssertFilledValid},
    {.name = "cold_path", .is = Intrinsic::Nothing},
    {.name = "black_box", .is = Intrinsic::Same},
    {.name = "likely", .is = Intrinsic::Same},
    {.name = "unlikely", .is = Intrinsic::Same},
    {.name = "unreachable", .is = Intrinsic::Trap},
    {.name = "abort", .is = Intrinsic::Trap},
    {.name = "abort_immediate", .is = Intrinsic::Trap},
});

/* ... and its atomics', whose names go on with the order: atomic_or_acq */
static constexpr auto atomic_names = std::to_array<IntrinsicRow>({
    {.name = "load", .is = Intrinsic::AtomicLoad},
    {.name = "store", .is = Intrinsic::AtomicStore},
    {.name = "xchg", .is = Intrinsic::AtomicExchange},
    {.name = "cxchg", .is = Intrinsic::AtomicCompareExchange},
    {.name = "cxchgweak", .is = Intrinsic::AtomicCompareExchange},
    {.name = "xadd", .is = Intrinsic::AtomicAdd},
    {.name = "xsub", .is = Intrinsic::AtomicSubtract},
    {.name = "and", .is = Intrinsic::AtomicAnd},
    {.name = "or", .is = Intrinsic::AtomicOr},
    {.name = "xor", .is = Intrinsic::AtomicXor},
    {.name = "nand", .is = Intrinsic::AtomicNand},
    {.name = "min", .is = Intrinsic::AtomicLesser},
    {.name = "umin", .is = Intrinsic::AtomicLesser},
    {.name = "max", .is = Intrinsic::AtomicGreater},
    {.name = "umax", .is = Intrinsic::AtomicGreater},
    {.name = "fence", .is = Intrinsic::AtomicFence},
    {.name = "singlethreadfence", .is = Intrinsic::Nothing},
});

/* what the C library has: sinf64 is its sin, and sinf16's, sinf32 its sinf;
   empty: none */
static std::string_view library_function(std::string_view intrinsic,
                                         std::string_view &suffix)
{
    suffix = "";
    if (intrinsic == "powif32")
        return "__powisf2";
    if (intrinsic == "powif128")
        return "__powitf2";
    if (intrinsic == "powif64" || intrinsic == "powif16")
        return "__powidf2";
    /* (it may round once or twice) */
    if (intrinsic == "fmuladdf32")
        return "fmaf";
    if (intrinsic == "fmuladdf64" || intrinsic == "fmuladdf16")
        return "fma";
    if (intrinsic == "round_ties_evenf32")
        return "rintf";
    if (intrinsic == "round_ties_evenf64" || intrinsic == "round_ties_evenf16")
        return "rint";
    constexpr std::string_view quad = "f128";
    constexpr size_t digits = 3;
    if (intrinsic.size() <= digits)
        return {};
    if (intrinsic.ends_with(quad)) {
        intrinsic.remove_suffix(quad.size());
        for (std::string_view name :
             {"pow", "exp", "exp2", "log", "log2", "log10", "sin", "cos"})
            if (intrinsic == name) {
                suffix = quad;
                return name;
            }
        return {};
    }
    std::string_view of = intrinsic;
    of.remove_prefix(of.size() - digits);
    intrinsic.remove_suffix(digits);
    if (of == "f32")
        suffix = "f";
    else if (of != "f64" && of != "f16")
        return {};
    for (std::string_view name :
         {"trunc", "fabs", "copysign", "fma", "pow", "exp", "exp2", "log",
          "log2", "log10", "floor", "ceil", "round", "rint", "nearbyint", "sin",
          "cos"})
        if (intrinsic == name)
            return name;
    return {};
}

static Intrinsic intrinsic_named(const Unit &unit, Name name)
{
    std::string_view text{unit.text_of(name),
                          static_cast<size_t>(unit.length_of(name))};
    constexpr std::string_view atomic = "atomic_";
    if (text.starts_with(atomic)) {
        text.remove_prefix(atomic.size());
        text = text.substr(0, text.find('_'));
        for (const IntrinsicRow &row : atomic_names)
            if (text == row.name)
                return row.is;
        return Intrinsic::None;
    }
    for (const IntrinsicRow &row : intrinsic_names)
        if (unit.is_named(name, row.name))
            return row.is;
    if (quad_function(text))
        return Intrinsic::OfQuad;
    return Intrinsic::None;
}

/* ---- attributes ---- */

/* what is said of code that this compiler does the same without */
static constexpr auto hints = std::to_array<const char *>(
    {"inline", "cold", "allow", "warn", "deny", "forbid", "expect", "must_use",
     "doc", "rustfmt", "clippy", "deprecated", "non_exhaustive", "should_panic",
     "ignore", "automatically_derived", "feature",
     /* (a library that is not a part of C's is named by -l) */
     "link", "no_link",
     /* what only lints, documents, or the borrow checker look at */
     "stable", "unstable", "may_dangle", "must_not_suspend", "fundamental",
     "coverage", "optimize", "type_length_limit", "windows_subsystem",
     "collapse_debuginfo", "debugger_visualizer", "allow_internal_unstable",
     "allow_internal_unsafe", "needs_allocator", "no_builtins", "ffi_const",
     "ffi_pure", "unstable_feature_bound", "warn_unused", "register_tool",
     "deprecated_safe",
     /* (an error but in a crate that this compiler does not make) */
     "proc_macro", "proc_macro_derive", "proc_macro_attribute",
     /* (Windows' and a sanitizer's) */
     "link_ordinal", "cfi_encoding", "patchable_function_entry",
     /* what only the standard library's crates are */
     "compiler_builtins", "default_lib_allocator", "profiler_runtime",
     /* a state machine's jumps, which are the same without */
     "loop_match", "const_continue",
     /* (Parser::is_coroutine_next) */
     "coroutine"});

/* ... of the compiler's own that a program may have: its tests do */
static constexpr auto own_hints = std::to_array<const char *>(
    {"rustc_const_stable",
     "rustc_const_unstable",
     "rustc_dummy",
     "rustc_error",
     "rustc_strict_coherence",
     "rustc_unchecked_type_alias",
     "rustc_never_type_options",
     "rustc_regions",
     "rustc_coinductive",
     "rustc_do_not_const_check",
     "rustc_default_body_unstable",
     "rustc_diagnostic_item",
     "prelude_import",
     "pattern_complexity_limit",
     "sanitize",
     "pin_v2",
     "cfg_eval",
     "rustc_macro_transparency",
     "rustc_insignificant_dtor",
     "rustc_on_unimplemented",
     "rustc_allow_const_fn_unstable",
     "rustc_allow_incoherent_impl",
     "rustc_has_incoherent_inherent_impls",

     "rustc_conversion_suggestion",
     "rustc_layout_scalar_valid_range_start",
     "rustc_layout_scalar_valid_range_end",
     "rustc_nonnull_optimization",
     "rustc_no_implicit_autorefs",
     "rustc_specialization_trait",
     "rustc_allow_lifetime_dependent_specialization",
     "rustc_promotable",
     "rustc_must_implement_one_of",
     "rustc_lint",
     "rustc_confusables",
     "rustc_pass_indirectly_in_non_rustic_abis",
     "rustc_no_mir_inline",
     "rustc_doc_primitive",
     "rustc_partition"});

/* ... and of core's, by its beginning */
static constexpr auto core_hints =
    std::to_array<const char *>({"stable",
                                 "unstable",
                                 "rustc_",
                                 "fundamental",
                                 "allow_internal_un",
                                 "alloc_error_handler",
                                 "panic_runtime",
                                 "panic_handler",
                                 "may_dangle",
                                 "prelude_import",
                                 "no_core",
                                 "needs_allocator",
                                 "crate_",
                                 "link",
                                 "used",
                                 "miri",
                                 "marker",
                                 "coverage",
                                 "must_not_suspend",
                                 "optimize",
                                 "ffi_const"});

static bool is_hint(const Unit &unit, Name name, bool in_core)
{
    bool found = false;
    for (const char *hint : hints)
        found = found || unit.is_named(name, hint);
    std::string_view text(unit.text_of(name),
                          static_cast<size_t>(unit.length_of(name)));
    for (const char *hint : own_hints)
        found = found || text.starts_with(hint);
    for (const char *hint : core_hints)
        found = found || (in_core && text.starts_with(hint));
    return found;
}

/* the rest of an attribute, up to what ends it: its ], or in a cfg_attr a
   comma or the ) */
void Parser::skip_attribute_arguments()
{
    while (!at(TokenKind::End) && !closes(current.kind) &&
           !at(TokenKind::Comma))
        skip_tree();
}

struct DeriveRow {
    const char *name;
    uint32_t flag;
};
static constexpr auto derives = std::to_array<DeriveRow>({
    {.name = "Debug", .flag = derive::Debug},
    {.name = "Clone", .flag = derive::Clone},
    {.name = "Copy", .flag = derive::Copy},
    {.name = "PartialEq", .flag = derive::PartialEq},
    {.name = "Eq", .flag = derive::Eq},
    {.name = "PartialOrd", .flag = derive::PartialOrd},
    {.name = "Ord", .flag = derive::Ord},
    {.name = "Default", .flag = derive::Default},
    {.name = "Hash", .flag = derive::Hash},
    {.name = "ConstParamTy", .flag = derive::ConstParamTy},
    {.name = "CoercePointee", .flag = derive::CoercePointee},
    {.name = "From", .flag = derive::From},
});

/* the ::core::fmt:: of a trait or attribute's path, up to its last name */
void Parser::skip_library_path()
{
    take(TokenKind::PathSeparator);
    if (!at_word("core") && !at_word("std") && !at_word("alloc"))
        return;
    while (tokens[position + 1].kind == TokenKind::PathSeparator) {
        advance();
        advance();
    }
}

List<Derived> Parser::with_derived(List<Derived> before, Derived last)
{
    OwnedArray<Derived> all;
    for (const Derived &one : before)
        all.push_back(one);
    all.push_back(last);
    return unit.pool.list(all);
}

/* what is built in, by the first name of its path */
void Parser::name_in_passing(Name name)
{
    if (!scope->in_core)
        unit.named_in_passing.push_back({.scope = scope, .name = name});
}

void Parser::derive_list(Attributes &given, bool is_constant)
{
    expect(TokenKind::LeftParenthesis);
    /* (a macro's $d:path, or $d:ty) */
    bool is_fragment = take(TokenKind::OpenGroup);
    while (at(TokenKind::Identifier) || at(TokenKind::PathSeparator) ||
           at(TokenKind::Crate) || at(TokenKind::SelfValue) ||
           at(TokenKind::DollarCrate) || at(TokenKind::Super)) {
        const Location where = current.at;
        if (const MacroRules *m = attribute_macro(MacroRule::Use::Derive)) {
            OwnedArray<AttributeMacro> named;
            for (const AttributeMacro &before : given.derived_by)
                named.push_back(before);
            named.push_back(
                {.macro = m, .use = MacroRule::Use::Derive, .at = where});
            given.derived_by = unit.pool.list(named);
            if (!m->helpers.empty()) {
                OwnedArray<Name> known;
                for (const List<Name> &some : {helpers, m->helpers})
                    for (const Name one : some)
                        known.push_back(one);
                helpers = unit.pool.list(known);
            }
            if (is_fragment)
                expect(TokenKind::CloseGroup);
            if (!take(TokenKind::Comma))
                break;
            is_fragment = take(TokenKind::OpenGroup);
            continue;
        }
        if (at(TokenKind::Identifier))
            name_in_passing(current.name);
        skip_library_path();
        const DeriveRow *found = nullptr;
        for (const DeriveRow &row : derives)
            if (unit.is_named(current.name, row.name))
                found = &row;
        /* (the stand-in for core has no Hash) */
        if (found && (found->flag != derive::Hash || unit.alloc)) {
            given.derives |= found->flag;
            given.derived =
                with_derived(given.derived, {.flag = found->flag,
                                             .at = current.at,
                                             .is_constant = is_constant});
        } else if (!scope->in_core) {
            if (at(TokenKind::Identifier) && !given.is_left_out)
                refuse(current.at, nullptr,
                       unit.joined("cannot find derive macro `",
                                   unit.text_at(current), "` in this scope"));
        }
        advance();
        while (take(TokenKind::PathSeparator))
            advance();
        if (is_fragment)
            expect(TokenKind::CloseGroup);
        if (!take(TokenKind::Comma))
            break;
        is_fragment = take(TokenKind::OpenGroup);
    }
    expect(TokenKind::RightParenthesis);
}

/* target_feature(enable = "avx2,bmi2", ...), behind its name */
void Parser::target_features(Attributes &given)
{
    const bool is_arm = unit.architecture() == "aarch64";
    expect(TokenKind::LeftParenthesis);
    while (at_word("enable")) {
        advance();
        expect(TokenKind::Equal);
        /* (a macro's $feature:literal) */
        const bool is_fragment = take(TokenKind::OpenGroup);
        std::string_view names = Unit::string_of(current);
        bool is_first = true;
        while (at(TokenKind::String) && (is_first || !names.empty())) {
            is_first = false;
            std::string_view name = names;
            if (const size_t end = names.find(',');
                end != std::string_view::npos)
                name.remove_suffix(names.size() - end);
            names.remove_prefix(std::min(name.size() + 1, names.size()));
            const Features found = feature_named(name, is_arm);
            given.features |= found;
            if (!found && !given.unknown_feature_at.at) {
                given.unknown_feature_at = current.at;
                given.unknown_feature = name;
            }
        }
        expect(TokenKind::String);
        if (is_fragment)
            expect(TokenKind::CloseGroup);
        if (!take(TokenKind::Comma))
            break;
    }
    expect(TokenKind::RightParenthesis);
}

/* what else is said of a naked function has to make sense for a text */
void Parser::refuse_naked(const Function &f, const Attributes &given)
{
    if (f.is_naked && (given.is_inline || given.is_tracked || given.is_test))
        refuse(f.at, "E0736", "attribute incompatible with `#[unsafe(naked)]`");
}

/* what a program without std has in its place (CrateLowering::called_symbol);
   one that is left out by its #[cfg] is none */
void Parser::handler(Function &f, const Attributes &given)
{
    if (given.is_left_out || scope->in_core)
        return;
    if (given.is_allocation_handler) {
        if (unit.allocation_handler)
            unit.error(f.at, nullptr,
                       "cannot define multiple allocation error handlers");
        unit.allocation_handler = &f;
    }
    if (!given.is_panic_handler)
        return;
    if (unit.panic_handler)
        unit.error(f.at, "E0152", "found duplicate lang item `panic_impl`");
    unit.panic_handler = &f;
    const char *what = nullptr;
    if (given.is_tracked)
        what = "`#[panic_handler]` function is not allowed to have "
               "`#[track_caller]`";
    else if (given.features)
        what = "`#[panic_handler]` function is not allowed to have "
               "`#[target_feature]`";
    if (what)
        unit.error(f.at, nullptr, "%s", what);
}

/* #[linkage = "..."], behind its name: LLVM's kinds.  A definition that may be
   left out if nothing uses it is not */
void Parser::linkage(Attributes &given)
{
    expect(TokenKind::Equal);
    const std::string_view kind = Unit::string_of(current);
    if (kind == "extern_weak")
        given.is_weak = true;
    else if (kind.starts_with("weak") || kind.starts_with("linkonce") ||
             kind == "common")
        given.placement.is_weak = true;
    else if (kind != "external" && kind != "internal" && kind != "private" &&
             kind != "available_externally")
        unsupported("this linkage");
    expect(TokenKind::String);
}

/* = "text", or (name = "text") */
List<uint8_t> Parser::test_text(const char *name)
{
    const bool is_list = name && take(TokenKind::LeftParenthesis);
    if (is_list) {
        if (!at_word(name))
            fail(name);
        advance();
    }
    List<uint8_t> text;
    if (is_list || at(TokenKind::Equal)) {
        expect(TokenKind::Equal);
        text = current.literal->text;
        expect(TokenKind::String);
    }
    if (is_list) {
        take(TokenKind::Comma);
        expect(TokenKind::RightParenthesis);
    }
    return text;
}

/* the "text" of name = "text", which a macro may have written */
std::string_view Parser::attribute_text()
{
    if (at(TokenKind::String)) {
        refuse_string_suffix();
        const std::string_view text = Unit::string_of(current);
        advance();
        return text;
    }
    const Expression *made = expression();
    if (!failed && made->kind != Expression::Kind::String)
        fail("a string");
    return {
        static_cast<const char *>(static_cast<const void *>(made->text.items)),
        made->text.count};
}

/* the arguments of #[doc], #[link] and #[used] that ask for features */
void Parser::gate_arguments(Name name)
{
    if (!at(TokenKind::LeftParenthesis))
        return;
    const uint32_t before = unit.gated.size();
    const bool is_doc = unit.is_named(name, "doc");
    const Token &first = ahead(1);
    const std::string_view word = unit.text_at(first);
    if (unit.is_named(name, "used"))
        gate(first.at, "used_with_arg",
             unit.joined("`#[used(", word, ")]` is currently unstable"));
    if (is_doc && (word == "cfg" || word == "auto_cfg"))
        gate(first.at, "doc_cfg", "`#[doc(cfg)]` is experimental");
    if (is_doc && word == "masked")
        gate(first.at, "doc_masked", "`#[doc(masked)]` is experimental");
    if (is_doc && word == "notable_trait")
        gate(first.at, "doc_notable_trait",
             "`#[doc(notable_trait)]` is experimental");
    if (is_doc && word == "rust_logo")
        gate(first.at, "rustdoc_internals",
             "the `#[doc(rust_logo)]` attribute is used for Rust branding");
    if (is_doc && (word == "keyword" || word == "attribute" ||
                   word == "fake_variadic" || word == "search_unbox"))
        gate(
            first.at, "rustdoc_internals",
            unit.joined("`#[doc(", word, ")]` is meant for internal use only"));
    const uint32_t end = closing(position);
    for (uint32_t n = 1; unit.is_named(name, "link") && position + n < end; n++)
        if (at_word_token(n, "cfg"))
            gate(ahead(n).at, "link_cfg", "link cfg is unstable");
    for (uint32_t i = before; i < unit.gated.size(); i++)
        unit.gated[i].is_of_item = true;
}

struct LintLevelName {
    const char *name;
    LintLevel level;
};
static constexpr auto lint_levels = std::to_array<LintLevelName>({
    {.name = "allow", .level = LintLevel::Allow},
    {.name = "expect", .level = LintLevel::Expect},
    {.name = "warn", .level = LintLevel::Warn},
    {.name = "deny", .level = LintLevel::Deny},
    {.name = "forbid", .level = LintLevel::Forbid},
});

static const LintLevelName *lint_level_named(const Unit &unit, Name name)
{
    for (const LintLevelName &row : lint_levels)
        if (unit.is_named(name, row.name))
            return &row;
    return nullptr;
}

/* the name of a lint, which rustc has, had or does not know */
void Parser::check_lint(const Token &t)
{
    const std::string_view name = unit.written(t.name);
    unit.has_levels = true;
    if (const std::string_view *now = lint_renamed(name))
        unit.lint(Lint::RenamedLints, t.at,
                  "lint `%.*s` has been renamed to `%s`",
                  unit.length_of(t.name), unit.text_of(t.name), now->data());
    else if (const std::string_view *why = lint_removed(name))
        unit.lint(Lint::RenamedLints, t.at, "lint `%.*s` has been removed: %s",
                  unit.length_of(t.name), unit.text_of(t.name), why->data());
    else if (const std::string_view *feature = lint_feature(name))
        unit.unstable_lints.push_back(
            {.name = t.name, .feature = *feature, .at = t.at});
    else if (!is_lint_known(name))
        unit.lint(Lint::UnknownLints, t.at, "unknown lint: `%.*s`",
                  unit.length_of(t.name), unit.text_of(t.name));
}

/* (unused, clippy::all, reason = "...") */
void Parser::lint_level(Attributes &given, LintLevel level)
{
    if (!at(TokenKind::LeftParenthesis)) {
        skip_attribute_arguments();
        return;
    }
    check_lint_names();
    advance();
    OwnedArray<LintRange> levels;
    for (const LintRange &before : given.levels)
        levels.push_back(before);
    while (!at(TokenKind::End) && !closes(current.kind)) {
        /* (the one lint that is an error unless it is allowed) */
        if (level <= LintLevel::Warn)
            given.allows_overflow =
                given.allows_overflow || at_word("overflowing_literals");
        OwnedArray<Lint> named;
        const TokenKind behind = ahead(1).kind;
        /* (clippy::all) */
        const bool is_ours =
            at(TokenKind::Identifier) && !scope->in_core &&
            tokens[position - 1].kind != TokenKind::PathSeparator;
        if (is_ours && !matching &&
            (behind == TokenKind::Comma ||
             behind == TokenKind::RightParenthesis))
            check_lint(current);
        if (is_ours)
            lints_named(unit.written(current.name), named);
        for (const Lint lint : named)
            levels.push_back(
                {.lint = lint,
                 .level = level,
                 .at = current.at,
                 .name = current.name,
                 .is_group = !is_lint(unit.written(current.name))});
        skip_tree();
    }
    expect(TokenKind::RightParenthesis);
    given.levels = unit.pool.list(levels);
    unit.has_levels = unit.has_levels || !given.levels.empty();
}

void Parser::keep_levels(const Attributes &given, uint32_t first, uint32_t last)
{
    const uint32_t end = last;
    const Location from = tokens[first].at;
    /* (a macro's own tokens: what it is given is somewhere else) */
    while (last > first && (tokens[last].at.expansion != from.expansion ||
                            tokens[last].at.at < from.at))
        last--;
    if (given.is_deprecated)
        unit.deprecated_ranges.push_back({.expansion = from.expansion,
                                          .from = from.at,
                                          .to = tokens[last].at.at,
                                          .note = given.deprecated_note});
    if (given.has_stability)
        unit.stable_ranges.push_back({.expansion = from.expansion,
                                      .from = from.at,
                                      .to = tokens[last].at.at,
                                      .is = given.stability});
    for (LintRange r : given.levels) {
        r.expansion = from.expansion;
        r.from = from.at;
        r.to = tokens[last].at.at;
        unit.lint_ranges.push_back(r);
    }
    if (given.levels.empty())
        return;
    /* (an item that a macro writes with a name it is given: that is not
       between the two) */
    OwnedArray<LintRange> others;
    for (uint32_t n = first; n <= end; n++) {
        const Location at = tokens[n].at;
        if (at.expansion == from.expansion)
            continue;
        LintRange *known = nullptr;
        for (LintRange &r : others)
            if (r.expansion == at.expansion)
                known = &r;
        if (!known) {
            others.push_back(
                {.expansion = at.expansion, .from = at.at, .to = at.at});
            known = &others.back();
        }
        known->from = std::min(known->from, at.at);
        known->to = std::max(known->to, at.at);
    }
    for (const LintRange &other : others)
        for (LintRange r : given.levels) {
            r.expansion = other.expansion;
            r.from = other.from;
            r.to = other.to;
            unit.lint_ranges.push_back(r);
        }
}

/* whether what is deprecated since then, by a version of the library, is so
   in the one we have */
static bool is_past(std::string_view since)
{
    constexpr std::string_view first = "1.";
    if (!since.starts_with(first))
        return false;
    since.remove_prefix(first.size());
    constexpr uint32_t newest = 97;
    uint32_t minor = 0;
    for (const char c : since) {
        if (c < '0' || c > '9')
            break;
        minor = (minor * 10) + static_cast<uint32_t>(c - '0');
    }
    return minor <= newest;
}

/* the lint unsafe_code for f, declared at `at` */
void Parser::check_unsafe_code(const Attributes &given, const Function &f,
                               Location at, bool is_method)
{
    const char *what = "function";
    if (is_method)
        what = "method";
    check_symbols(given, what);
    if (!f.is_unsafe)
        return;
    const char *does = "declaration";
    if (is_method && f.body)
        does = "implementation";
    unit.lint(Lint::UnsafeCode, at, "%s of an `unsafe` %s", does, what);
}

/* #[deprecated], = "note" or (since = "1.2.3", note = "note") */
void Parser::deprecated(Attributes &given)
{
    given.is_deprecated = true;
    uint32_t end = position + 2;
    if (at(TokenKind::LeftParenthesis))
        end = closing(position);
    else if (!at(TokenKind::Equal))
        return;
    const bool has_versions =
        scope->in_core || unit.has_feature(*scope->root(), "staged_api");
    Name named;
    for (uint32_t n = position; n < end; n++) {
        const Token &t = tokens[n];
        if (t.kind == TokenKind::Identifier)
            named = t.name;
        if (t.kind != TokenKind::String)
            continue;
        const std::string_view text = Unit::string_of(t);
        if (named && unit.is_named(named, "since")) {
            if (has_versions && !is_past(text))
                given.is_deprecated = false;
        } else if (!named || unit.is_named(named, "note")) {
            given.deprecated_note = unit.intern(text);
        }
    }
    skip_attribute_arguments();
}

/* (feature = "a", issue = "1", implied_by = "b") */
void Parser::stability(Attributes &given, bool is_stable)
{
    given.has_stability = true;
    if (!at(TokenKind::LeftParenthesis))
        return;
    const uint32_t end = closing(position);
    bool is_soft = false;
    Stability is{.is_allowed_through = given.stability.is_allowed_through};
    for (uint32_t n = position + 1; n < end; n++) {
        const Token &t = tokens[n];
        if (t.kind != TokenKind::Identifier)
            continue;
        is_soft = is_soft || unit.is_named(t.name, "soft");
        const bool is_feature = unit.is_named(t.name, "feature");
        if (!is_feature && !unit.is_named(t.name, "implied_by"))
            continue;
        while (n < end && tokens[n].kind != TokenKind::String)
            n++;
        if (n == end)
            break;
        const Name named = unit.intern(Unit::string_of(tokens[n]));
        if (is_feature)
            is.feature = named;
        else
            is.implied_by = named;
    }
    if (is_stable || is_soft)
        is.feature = is.implied_by = {};
    given.stability = is;
    skip_attribute_arguments();
}

/* whether the token at n begins an item or `let`: a `,` is inside of it */
bool Parser::has_commas(uint32_t n) const
{
    if (tokens[n].kind == TokenKind::Pub) {
        n++;
        if (tokens[n].kind == TokenKind::LeftParenthesis)
            n = closing(n) + 1;
    }
    for (; n + 1 < tokens.count; n++) {
        const Token &next = tokens[n + 1];
        const bool is_named = next.kind == TokenKind::Identifier ||
                              next.kind == TokenKind::OpenGroup;
        switch (tokens[n].kind) {
        case TokenKind::Impl:
        case TokenKind::Let:
            return true;
        case TokenKind::Fn:
        case TokenKind::Struct:
        case TokenKind::Enum:
        case TokenKind::Trait:
        case TokenKind::Type:
        case TokenKind::Static:
            return is_named;
        case TokenKind::Const:
            if (is_named)
                return true;
            break;
        case TokenKind::Unsafe:
        case TokenKind::Async:
        case TokenKind::Extern:
        case TokenKind::String:
            break;
        default:
            return unit.is_named(tokens[n].name, "union") && is_named;
        }
    }
    return false;
}

/* the last token of the item, statement, field or arm that is next: a `;`, a
   `,`, or what closes its braces */
uint32_t Parser::item_end() const
{
    const bool is_whole = has_commas(position);
    const TokenKind first = tokens[position].kind;
    /* (these have a value, which may have braces) */
    const bool has_value =
        first == TokenKind::Let || first == TokenKind::Static;
    bool is_arm = false;
    uint32_t n = position;
    for (; n < tokens.count; n++) {
        const TokenKind kind = tokens[n].kind;
        if (kind == TokenKind::End || closes(kind))
            return n;
        if (kind == TokenKind::Semicolon ||
            (kind == TokenKind::Comma && !is_whole))
            return n;
        is_arm = is_arm || kind == TokenKind::FatArrow;
        if (!opens(kind))
            continue;
        n = closing(n);
        if (kind == TokenKind::LeftBrace && !has_value &&
            tokens[n + 1].kind != TokenKind::Else &&
            tokens[n + 1].kind != TokenKind::FatArrow)
            return n;
    }
    return tokens.count - 1;
}

/* what #![feature(...)] had once */
static constexpr std::string_view removed_features =
    "capture_disjoint_fields concat_idents doc_keyword doc_primitive effects "
    "external_doc generators inline_const_pat macro_reexport no_coverage "
    "no_sanitize plugin test_removed_feature unsized_locals";

/* one attribute, without its #[ ] */
void Parser::attribute(Attributes &given)
{
    if (unit.has_attribute_macros && item_attribute(given))
        return;
    /* #[unsafe(no_mangle)] */
    bool wrapped = take(TokenKind::Unsafe);
    if (wrapped)
        expect(TokenKind::LeftParenthesis);
    if (implements(given, wrapped)) {
        if (wrapped)
            expect(TokenKind::RightParenthesis);
        return;
    }
    /* (a macro's $name:path, or $name:ty) */
    const bool is_fragment = take(TokenKind::OpenGroup);
    Location where = current.at;
    skip_library_path();
    Name name = identifier();
    if (is_fragment)
        take(TokenKind::CloseGroup);
    /* #[tool::a], of what #![register_tool(tool)] names; core's are `lint` */
    bool is_of_tool = (scope->in_core && unit.is_named(name, "lint")) ||
                      unit.is_named(name, "rust_analyzer") ||
                      unit.is_named(name, "miri");
    for (const Name tool : scope->root()->tools)
        is_of_tool = is_of_tool || tool == name;
    if (is_of_tool && at(TokenKind::PathSeparator)) {
        while (take(TokenKind::PathSeparator))
            identifier();
        skip_attribute_arguments();
        return;
    }
    /* #[must_use::skip] */
    if (at(TokenKind::PathSeparator) && !scope->in_core && !given.unknown &&
        (is_known_attribute(std::string_view(
             unit.text_of(name), static_cast<size_t>(unit.length_of(name)))) ||
         unit.is_named(name, "macro_escape"))) {
        given.unknown = name;
        given.unknown_at = where;
        given.is_unknown_path = true;
        while (take(TokenKind::PathSeparator))
            identifier();
        skip_attribute_arguments();
        return;
    }
    if (!given.is_left_out)
        gate_attribute(where, name);
    if (!check_attribute(given, where, name, wrapped)) {
        /* (its arguments are not what it has) */
    } else if (unit.is_named(name, "derive") ||
               unit.is_named(name, "derive_const")) {
        derive_list(given, unit.is_named(name, "derive_const"));
    } else if ((scope->in_core || scope->root()->has_own_core) &&
               (unit.is_named(name, "lang") ||
                unit.is_named(name, "rustc_diagnostic_item"))) {
        expect(TokenKind::Equal);
        /* (a macro's fragment, or a concat!, which no name we know is) */
        const bool is_group = take(TokenKind::OpenGroup);
        /* (an item with both is known by the first) */
        if (at(TokenKind::String) &&
            (!given.lang || unit.is_named(name, "lang")))
            given.lang = unit.intern(Unit::string_of(current));
        skip_attribute_arguments();
        if (is_group)
            expect(TokenKind::CloseGroup);
    } else if (unit.is_named(name, "track_caller")) {
        given.is_tracked = true;
        given.tracked_at = where;
    } else if (unit.is_named(name, "naked")) {
        given.is_naked = true;
    } else if (unit.is_named(name, "eii") ||
               unit.is_named(name, "unsafe_eii")) {
        declares_implementable(given, where, unit.is_named(name, "unsafe_eii"));
    } else if (unit.is_named(name, "eii_declaration")) {
        names_implementable(given, where);
    } else if ((unit.is_named(name, "requires") ||
                unit.is_named(name, "ensures")) &&
               at(TokenKind::LeftParenthesis)) {
        name_in_passing(name);
        contract_clause(unit.is_named(name, "ensures"));
    } else if (unit.is_named(name, "rustc_std_internal_symbol")) {
        given.is_internal = scope->in_core;
        given.keeps_name = !scope->in_core;
    } else if (unit.is_named(name, "rustc_inherit_overflow_checks")) {
        given.inherits_overflow = true;
    } else if (unit.is_named(name, "rustc_insignificant_dtor")) {
        given.has_minor_destructor = true;
    } else if (unit.is_named(name, "rustc_nounwind")) {
        given.never_panics = true;
    } else if (unit.is_named(name, "rustc_comptime")) {
        given.is_compile_time = true;
    } else if (unit.is_named(name, "rustc_do_not_const_check")) {
        given.is_unchecked = true;
    } else if (unit.is_named(name, "rustc_allow_const_fn_unstable")) {
        given.is_unchecked = true;
        skip_attribute_arguments();
    } else if (unit.is_named(name, "no_mangle")) {
        given.keeps_name = true;
    } else if (unit.is_named(name, "link_name") ||
               unit.is_named(name, "export_name")) {
        expect(TokenKind::Equal);
        std::string_view symbol = attribute_text();
        /* (LLVM's mark of a name that gets no underscore) */
        if (symbol.starts_with('\1'))
            symbol.remove_prefix(1);
        given.link_name = unit.intern(symbol);
    } else if (unit.is_named(name, "linkage")) {
        linkage(given);
    } else if (unit.is_named(name, "link_section")) {
        expect(TokenKind::Equal);
        given.placement.section = unit.intern(Unit::string_of(current));
        expect(TokenKind::String);
    } else if ((unit.is_named(name, "rustc_align") ||
                unit.is_named(name, "rustc_align_static")) &&
               at(TokenKind::LeftParenthesis)) {
        /* (the greatest of several) */
        given.placement.align = std::max(given.placement.align, alignment());
    } else if (unit.is_named(name, "rustc_simd_monomorphize_lane_limit")) {
        expect(TokenKind::Equal);
        uint64_t most = 0;
        for (const char digit : Unit::string_of(current))
            if (digit >= '0' && digit <= '9' &&
                most <= Representation::most_lanes)
                most = most * 10 + static_cast<uint64_t>(digit - '0');
        expect(TokenKind::String);
        given.representation.lanes = static_cast<uint32_t>(
            std::min<uint64_t>(most, Representation::most_lanes));
    } else if (unit.is_named(name, "thread_local")) {
        given.placement.is_thread = true;
    } else if (unit.is_named(name, "used") && !scope->in_core) {
        given.placement.is_kept = true;
        gate_arguments(name);
        skip_attribute_arguments();
    } else if (unit.is_named(name, "global_allocator") &&
               unit.has_newer_library) {
        given.is_allocator = true;
    } else if (unit.is_named(name, "panic_handler") && unit.has_newer_library) {
        given.is_panic_handler = true;
    } else if (unit.is_named(name, "alloc_error_handler") &&
               unit.has_newer_library) {
        given.is_allocation_handler = true;
    } else if (unit.is_named(name, "no_std")) {
        scope->root()->has_no_standard = true;
    } else if (unit.is_named(name, "rustc_main")) {
        given.is_main = true;
    } else if (unit.is_named(name, "no_core") && !scope->in_core) {
        scope->root()->has_own_core = true;
        unit.has_own_core = true;
        given.no_prelude = true;
    } else if (unit.is_named(name, "rustc_no_implicit_bounds")) {
        scope->root()->has_no_implicit_bounds = true;
    } else if (unit.is_named(name, "no_implicit_prelude")) {
        given.no_prelude = true;
    } else if (unit.is_named(name, "rustc_deprecated_safe_2024")) {
        given.was_safe = true;
        skip_attribute_arguments();
    } else if (unit.is_named(name, "marker")) {
        given.may_overlap = true;
    } else if (unit.is_named(name, "rustc_deny_explicit_impl")) {
        given.is_built_in = true;
    } else if (unit.is_named(name, "must_use")) {
        given.must_use = true;
        skip_attribute_arguments();
    } else if (unit.is_named(name, "must_not_suspend")) {
        given.must_not_suspend = true;
        skip_attribute_arguments();
    } else if (unit.is_named(name, "fundamental")) {
        given.is_fundamental = true;
    } else if (unit.is_named(name, "non_exhaustive")) {
        given.is_open = true;
        skip_attribute_arguments();
    } else if (unit.is_named(name, "pointee")) {
        given.is_pointee = true;
    } else if (unit.is_named(name, "rustc_dump_variances")) {
        gate_arguments(name);
        given.dumps_variances = where;
    } else if (unit.is_named(name, "may_dangle")) {
        given.may_dangle = true;
    } else if (unit.is_named(name, "default")) {
        given.is_default = true;
    } else if (unit.is_named(name, "rustc_builtin_macro") && !scope->in_core) {
        given.is_built_in = true;
        skip_attribute_arguments();
    } else if (unit.is_named(name, "rustc_intrinsic")) {
        given.is_intrinsic = true;
    } else if (unit.is_named(name, "stable") ||
               unit.is_named(name, "unstable")) {
        stability(given, unit.is_named(name, "stable"));
    } else if (unit.is_named(name, "deprecated")) {
        deprecated(given);
    } else if (unit.is_named(name, "allow_internal_unstable")) {
        OwnedArray<Name> allowed;
        const uint32_t end = tokens.count;
        for (uint32_t n = position; n < end && !closes(tokens[n].kind); n++)
            if (tokens[n].kind == TokenKind::Identifier)
                allowed.push_back(tokens[n].name);
        given.allowed = unit.pool.list(allowed);
        skip_attribute_arguments();
    } else if (unit.is_named(name, "rustc_allowed_through_unstable_modules")) {
        given.stability.is_allowed_through = true;
        skip_attribute_arguments();
    } else if (const LintLevelName *level = lint_level_named(unit, name)) {
        lint_level(given, level->level);
    } else if (unit.is_named(name, "feature")) {
        expect(TokenKind::LeftParenthesis);
        OwnedArray<Name> features;
        for (const Name before : scope->root()->features)
            features.push_back(before);
        while (!at(TokenKind::End) && !closes(current.kind)) {
            const TokenKind behind = ahead(1).kind;
            if (!scope->in_core && !at(TokenKind::Comma) &&
                (!at(TokenKind::Identifier) || behind == TokenKind::Equal ||
                 behind == TokenKind::LeftParenthesis)) {
                refuse(current.at, "E0565",
                       "malformed `feature` attribute input");
                while (!at(TokenKind::End) && !closes(current.kind) &&
                       !at(TokenKind::Comma))
                    skip_tree();
                continue;
            }
            if (at(TokenKind::Identifier) && !scope->in_core) {
                features.push_back(current.name);
                if (is_choice(removed_features, unit.text_at(current)))
                    refuse(current.at, "E0557", "feature has been removed");
            }
            if (at_word("deref_patterns"))
                scope->root()->has_deref_patterns = true;
            for (const char *feature :
                 {"adt_const_params", "min_adt_const_params",
                  "unsized_const_params"})
                if (at_word(feature))
                    scope->root()->has_structural_constants = true;
            for (const char *feature :
                 {"generic_const_exprs", "gca_const_items",
                  "gca_min_const_items", "generic_const_items",
                  "generic_const_parameter_types"})
                if (at_word(feature))
                    scope->root()->has_generic_constants = true;
            if (at_word("trivial_bounds"))
                scope->root()->has_trivial_bounds = true;
            if (at_word("fn_traits"))
                scope->root()->has_fn_traits = true;
            if (at_word("specialization") || at_word("min_specialization"))
                scope->root()->may_specialize = !scope->in_core;
            skip_tree();
        }
        scope->root()->features = unit.pool.list(features);
        if (!scope->in_core &&
            unit.has_feature(*scope->root(), "portable_simd"))
            read_portable_simd(unit);
        expect(TokenKind::RightParenthesis);
    } else if (unit.is_named(name, "rustc_always_gca")) {
        given.is_of_type = true;
    } else if (unit.is_named(name, "register_tool") ||
               unit.is_named(name, "register_attribute_tool") ||
               unit.is_named(name, "register_lint_tool")) {
        OwnedArray<Name> tools;
        for (const Name before : scope->root()->tools)
            tools.push_back(before);
        const uint32_t end = closing(position);
        for (uint32_t n = position + 1; n < end; n++)
            if (tokens[n].kind == TokenKind::Identifier)
                tools.push_back(tokens[n].name);
            else if (tokens[n].kind != TokenKind::Comma)
                unit.error(where, "E0539", "malformed `%.*s` attribute input",
                           unit.length_of(name), unit.text_of(name));
        scope->root()->tools = unit.pool.list(tools);
        skip_attribute_arguments();
    } else if (unit.is_named(name, "crate_type")) {
        expect(TokenKind::Equal);
        /* (any kind of library is one; what --crate-type=proc-macro makes is
           a program, whatever is written here) */
        if (scope == unit.root && Unit::string_of(current) != "bin" &&
            !unit.is_macros)
            unit.is_library = true;
        if (scope == unit.root && Unit::string_of(current) == "proc-macro")
            unit.is_macros = true;
        expect(TokenKind::String);
    } else if (unit.is_named(name, "crate_name") && at(TokenKind::Equal)) {
        advance();
        const std::string_view given_name = Unit::string_of(current);
        /* (--crate-id has said what it is among others) */
        if (scope == unit.root && !scope->name && is_crate_name(given_name))
            unit.root->name = unit.intern(std::string_view(
                unit.pool.text(given_name.data(), given_name.size(), "", 0, ""),
                given_name.size()));
        expect(TokenKind::String);
    } else if (unit.is_named(name, "no_main")) {
        unit.no_main = unit.no_main || scope == unit.root;
    } else if (unit.is_named(name, "macro_export")) {
        given.is_exported = true;
        given.has_local_inner = at(TokenKind::LeftParenthesis) &&
                                at_word_token(1, "local_inner_macros");
        skip_attribute_arguments();
    } else if (unit.is_named(name, "macro_use") ||
               unit.is_named(name, "macro_escape")) {
        /* (more than one: all that any of them names) */
        const bool is_list = take(TokenKind::LeftParenthesis);
        given.names_macros =
            is_list && (!given.keeps_macros || given.names_macros);
        given.keeps_macros = true;
        if (is_list) {
            OwnedArray<Name> names;
            for (const Name before : given.macros)
                names.push_back(before);
            while (at(TokenKind::Identifier)) {
                names.push_back(identifier());
                if (!take(TokenKind::Comma))
                    break;
            }
            given.macros = unit.pool.list(names);
            expect(TokenKind::RightParenthesis);
        }
    } else if (unit.is_macros && scope == unit.root &&
               macro_function(name, given)) {
        return;
    } else if (unit.is_named(name, "test")) {
        given.is_test = true;
        given.test_at = where;
    } else if (unit.is_named(name, "test_case")) {
        given.is_test_item = true;
        if (!unit.is_test || scope->root() != unit.root)
            given.is_left_out = true;
    } else if (unit.is_named(name, "test_runner") && scope == unit.root) {
        expect(TokenKind::LeftParenthesis);
        unit.test_runner = path(false);
        expect(TokenKind::RightParenthesis);
    } else if (unit.is_named(name, "reexport_test_harness_main") &&
               scope == unit.root) {
        expect(TokenKind::Equal);
        unit.test_main = unit.intern(Unit::string_of(current));
        expect(TokenKind::String);
    } else if (unit.is_named(name, "rustc_reservation_impl")) {
        given.is_reserved = true;
        skip_attribute_arguments();
    } else if (unit.is_named(name, "bench")) {
        given.is_left_out = true;
        skip_attribute_arguments();
    } else if (unit.is_named(name, "should_panic")) {
        given.test.panics = true;
        given.test.expected = test_text("expected");
    } else if (unit.is_named(name, "ignore")) {
        /* (the first of them counts) */
        const auto reason = test_text(nullptr);
        if (!given.test.is_ignored)
            given.test.reason = reason;
        given.test.is_ignored = true;
    } else if (unit.is_named(name, "cfg")) {
        if (!check_condition(where, position + 1, closing(position), "cfg")) {
            skip_tree();
        } else {
            expect(TokenKind::LeftParenthesis);
            if (!configuration())
                given.is_left_out = true;
            take(TokenKind::Comma);
            expect(TokenKind::RightParenthesis);
        }
    } else if (unit.is_named(name, "cfg_attr")) {
        if (!check_condition(where, position + 1, closing(position),
                             "cfg_attr")) {
            skip_tree();
            if (wrapped)
                expect(TokenKind::RightParenthesis);
            return;
        }
        expect(TokenKind::LeftParenthesis);
        bool holds = configuration();
        while (take(TokenKind::Comma) && !at(TokenKind::RightParenthesis)) {
            if (holds)
                attribute(given);
            else
                skip_attribute_arguments();
        }
        expect(TokenKind::RightParenthesis);
    } else if (unit.is_named(name, "recursion_limit")) {
        expect(TokenKind::Equal);
        uint32_t limit = 0;
        constexpr uint32_t most = 100000, ten = 10;
        for (uint8_t digit : current.literal->text)
            if (digit >= '0' && digit <= '9' && limit < most)
                limit = limit * ten + (digit - '0');
        scope->root()->recursion_limit = limit;
        expect(TokenKind::String);
    } else if (unit.is_named(name, "target_feature")) {
        target_features(given);
    } else if (unit.is_named(name, "define_opaque")) {
        expect(TokenKind::LeftParenthesis);
        OwnedArray<Path *> aliases;
        while (!at(TokenKind::RightParenthesis) && !at(TokenKind::End)) {
            aliases.push_back(path(false));
            if (!take(TokenKind::Comma))
                break;
        }
        expect(TokenKind::RightParenthesis);
        given.defines = unit.pool.list(aliases);
    } else if (unit.is_named(name, "rustc_legacy_const_generics")) {
        expect(TokenKind::LeftParenthesis);
        while (!at(TokenKind::RightParenthesis)) {
            given.constant_arguments |=
                uint32_t{1}
                << (static_cast<uint32_t>(current.literal->value) & 31);
            expect(TokenKind::Integer);
            if (!take(TokenKind::Comma))
                break;
        }
        constexpr uint32_t byte = 8;
        if (scope->in_core && !given.immediate_bits && !unit.has_newer_library)
            given.immediate_bits = byte;
        expect(TokenKind::RightParenthesis);
    } else if (scope->in_core && unit.is_named(name, "immediate_bits")) {
        expect(TokenKind::LeftParenthesis);
        given.immediate_bits = static_cast<uint32_t>(current.literal->value);
        expect(TokenKind::Integer);
        expect(TokenKind::RightParenthesis);
    } else if (unit.is_named(name, "diagnostic") &&
               at(TokenKind::PathSeparator)) {
        /* #[diagnostic::on_unimplemented(...)]: advice for messages */
        skip_attribute_arguments();
    } else if (unit.is_named(name, "path")) {
        expect(TokenKind::Equal);
        /* (the first one is it) */
        if (given.path.empty())
            given.path = current.literal->text;
        expect(TokenKind::String);
    } else if (unit.is_named(name, "repr")) {
        expect(TokenKind::LeftParenthesis);
        while (!at(TokenKind::RightParenthesis) && !at(TokenKind::End)) {
            represent(given);
            if (!take(TokenKind::Comma))
                break;
        }
        expect(TokenKind::RightParenthesis);
    } else {
        given.is_never_null =
            given.is_never_null ||
            unit.is_named(name, "rustc_layout_scalar_valid_range_start");
        given.is_promotable =
            given.is_promotable || unit.is_named(name, "rustc_promotable");
        given.is_inline = given.is_inline || unit.is_named(name, "inline");
        is_coroutine_next =
            is_coroutine_next || unit.is_named(name, "coroutine");
        const bool in_core = scope->in_core || scope->root()->has_own_core;
        gate_arguments(name);
        if (!in_core && unit.is_named(name, "doc") &&
            at(TokenKind::LeftParenthesis))
            check_doc(given);
        /* (what unwinds here has its own) */
        const bool is_personality =
            unit.is_named(name, "lang") && at(TokenKind::Equal) &&
            ahead(1).kind == TokenKind::String &&
            Unit::string_of(ahead(1)) == "eh_personality";
        if (!is_hint(unit, name, in_core) && !given.unknown &&
            !is_personality && !is_helper(given, name)) {
            given.unknown = name;
            given.unknown_at = where;
            while (take(TokenKind::PathSeparator)) {
                given.is_unknown_path = true;
                given.unknown = identifier();
            }
        }
        skip_attribute_arguments();
    }
    if (wrapped)
        expect(TokenKind::RightParenthesis);
}

/* is_parameter: a generic one's, which keeps what is said of it itself */
Attributes Parser::attributes(Around around)
{
    Attributes given;
    clauses = {};
    given.begins = position;
    const uint32_t gated = unit.gated.size();
    while (at(TokenKind::Hash)) {
        const uint32_t from = position;
        advance();
        expect(TokenKind::LeftBracket);
        attribute(given);
        expect(TokenKind::RightBracket);
        if (given.macro.macro && !given.macro.to) {
            given.macro.from = from;
            given.macro.to = position;
        }
        for (AttributeMacro &by : given.derived_by)
            if (!by.to) {
                by.from = from;
                by.to = position;
            }
    }
    if ((!given.levels.empty() || given.has_stability || given.is_deprecated) &&
        around != Around::Generic)
        keep_levels(given, given.begins, item_end());
    refuse_unknown(given);
    if (around != Around::Generic)
        refuse_implementable(given, around);
    if (!given.uses.empty() || !given.docs.empty())
        check_places(given, place_here(around));
    /* (nothing is wrong with those of what is not there, and those that a macro
       is given are looked at in what it makes) */
    if (given.macro.macro)
        unit.gated.resize(gated);
    if (given.is_left_out)
        unit.drop_refusals(gated);
    given.is_test = given.is_test && !given.is_left_out;
    if (given.is_test) {
        const bool is_misplaced =
            !matching && !at_macro_call() && !at_function();
        if (is_misplaced)
            misplaced_test(given);
        given.is_left_out =
            !is_misplaced && (!unit.is_test || scope->root() != unit.root);
    }
    return given;
}

/* behind the name of an attribute: whether it makes a function a procedural
   macro.  #[proc_macro_derive(Name, attributes(a, b))] */
bool Parser::macro_function(Name name, Attributes &given)
{
    MacroFunction &made = given.makes_macro;
    if (unit.is_named(name, "proc_macro"))
        made.use = MacroUse::Call;
    else if (unit.is_named(name, "proc_macro_attribute"))
        made.use = MacroUse::Attribute;
    else if (unit.is_named(name, "proc_macro_derive"))
        made.use = MacroUse::Derive;
    else
        return false;
    given.is_macro_function = true;
    if (made.use != MacroUse::Derive || !at(TokenKind::LeftParenthesis)) {
        skip_attribute_arguments();
        return true;
    }
    advance();
    made.name = identifier();
    if (take(TokenKind::Comma) && at_word("attributes")) {
        advance();
        expect(TokenKind::LeftParenthesis);
        OwnedArray<Name> names;
        while (!failed && !at(TokenKind::RightParenthesis)) {
            names.push_back(identifier());
            if (!take(TokenKind::Comma))
                break;
        }
        expect(TokenKind::RightParenthesis);
        made.helpers = unit.pool.list(names);
        take(TokenKind::Comma);
    }
    expect(TokenKind::RightParenthesis);
    return true;
}

/* whether what is next is a function, in a macro's fragment or not */
bool Parser::at_function() const
{
    for (uint32_t n = 0;; n++) {
        switch (ahead(n).kind) {
        case TokenKind::Fn:
            return true;
        case TokenKind::LeftParenthesis: /* pub(crate) */
            n = closing(position + n) - position;
            break;
        case TokenKind::OpenGroup:
        case TokenKind::CloseGroup:
        case TokenKind::Pub:
        case TokenKind::Const:
        case TokenKind::Async:
        case TokenKind::Unsafe:
        case TokenKind::Extern:
        case TokenKind::String:
            break;
        default:
            return false;
        }
    }
}

void Parser::misplaced_test(const Attributes &given)
{
    unit.error(given.test_at, nullptr,
               "the `#[test]` attribute may only be used on a free function");
}

/* given: an item's of an impl, a trait or an extern block */
void Parser::refuse_test(const Attributes &given)
{
    if (given.is_test && at_function())
        misplaced_test(given);
}

void Parser::refuse_unknown(const Attributes &given)
{
    /* (what a macro only matches is parsed again where it is used) */
    if (!given.unknown || given.is_left_out || failed || matching ||
        given.macro.macro || is_helper(given, given.unknown))
        return;
    const std::string_view name(
        unit.text_of(given.unknown),
        static_cast<size_t>(unit.length_of(given.unknown)));
    if (given.is_unknown_path)
        unit.error(given.unknown_at, "E0433",
                   "cannot find `%.*s` in this attribute's path",
                   unit.length_of(given.unknown), unit.text_of(given.unknown));
    else if (is_known_attribute(name))
        unit.error(given.unknown_at, nullptr,
                   "the attribute `%.*s` is not supported yet",
                   unit.length_of(given.unknown), unit.text_of(given.unknown));
    else
        refuse(given.unknown_at, nullptr,
               unit.joined("cannot find attribute `", name, "` in this scope"));
}

/* #![...] at the start of a file or `mod m {` */
void Parser::inner_attributes(Attributes &given, Around around)
{
    const uint32_t first = position;
    while (at(TokenKind::Hash) && ahead(1).kind == TokenKind::Not) {
        advance();
        advance();
        expect(TokenKind::LeftBracket);
        attribute(given);
        expect(TokenKind::RightBracket);
    }
    if (given.has_stability && !scope->parent)
        scope->at = tokens[first].at;
    if (!given.levels.empty() || given.has_stability) {
        uint32_t last = first;
        while (tokens[last].kind != TokenKind::End &&
               !closes(tokens[last].kind))
            if (opens(tokens[last].kind))
                last = closing(last) + 1;
            else
                last++;
        /* (the crate's: its other files' too) */
        const bool is_crate = scope == unit.root && !first;
        keep_levels(given, first, last);
        for (uint32_t n = 0; is_crate && n < given.levels.count; n++) {
            LintRange &r = unit.lint_ranges[unit.lint_ranges.size() - 1 - n];
            r.from = 0;
            r.to = UINT32_MAX;
        }
    }
    refuse_unknown(given);
    if (!given.uses.empty() || !given.docs.empty())
        check_places(given, place_here(around));
}

/* ---- conditional compilation ---- */

/* cfg(name = "value") of the target */
static bool target_has(const Unit &unit, Name name, std::string_view value,
                       bool in_core)
{
    /* (1.101's own would use its core::arch and core::simd) */
    if (in_core && unit.has_newer_library &&
        unit.is_named(name, "target_feature"))
        return false;
    return condition_holds(
        {.target = unit.target,
         .is_msvc = unit.is_msvc,
         .unwinds = unit.unwinds,
         .debug_format = unit.debug_format},
        {unit.text_of(name), static_cast<size_t>(unit.length_of(name))}, value);
}

/* by --cfg */
static bool is_given(const Module &crate, Name name, std::string_view value,
                     bool has_value)
{
    bool found = false;
    for (const Condition &c : crate.conditions)
        found = found || (c.name == name && c.has_value == has_value &&
                          c.value.count == value.size() &&
                          (value.empty() ||
                           !memcmp(c.value.items, value.data(), value.size())));
    return found;
}

/* what the library's own files are read as: what a crate's Cargo.toml or
   build.rs asks for when it is a part of std.  Miri is an interpreter: it has
   no vector instructions, no assembler and none of C's constructors */
static bool library_has(const Unit &unit, const Module &scope, Name name,
                        std::string_view value)
{
    if (unit.is_named(name, "__on_broken_pipe"))
        return is_given(*unit.root, name, value, true);
    /* (the vendored crates have less to them with it) */
    if (unit.has_newer_library && unit.is_named(name, "miri") &&
        (scope.root() == unit.standard || scope.root() == unit.core ||
         scope.root() == unit.alloc))
        return false;
    if (unit.is_named(name, "feature") && value == "backtrace")
        return unit.has_newer_library && scope.root() == unit.standard;
    if (unit.is_named(name, "feature"))
        return value == "rustc-internal-api" ||
               (unit.has_newer_library &&
                (value == "rustc-dep-of-std" || value == "nightly"));
    return value.empty() && (unit.is_named(name, "miri") ||
                             unit.is_named(name, "libc_core_cvoid") ||
                             unit.is_named(name, "libc_priv_mod_use") ||
                             unit.is_named(name, "libc_align") ||
                             unit.is_named(name, "libc_union"));
}

/* whether the Rust that is read is that or a later one: "1.50" */
bool Parser::is_version_since(std::string_view wanted) const
{
    constexpr uint32_t ten = 10, minor = 101, older_minor = 49;
    std::array<uint32_t, 3> own{1, older_minor, 0}, given{};
    if (unit.has_newer_library || !unit.standard)
        own[1] = minor;
    size_t part = 0;
    for (const char c : wanted)
        if (c == '.' && part + 1 < given.size())
            part++;
        else if (c >= '0' && c <= '9')
            given[part] = given[part] * ten + static_cast<uint32_t>(c - '0');
    return own >= given;
}

/* target(os = "linux", env = "gnu"), behind its parenthesis: all of them,
   each a target_... */
bool Parser::target_configuration()
{
    bool all_hold = true;
    while (at(TokenKind::Identifier) && !failed) {
        OwnedArray<char> name;
        for (const char c : std::string_view("target_"))
            name.push_back(c);
        for (const char c : std::string_view(
                 unit.text_of(current.name),
                 static_cast<size_t>(unit.length_of(current.name))))
            name.push_back(c);
        advance();
        expect(TokenKind::Equal);
        const List<char> kept = unit.pool.list(name);
        all_hold = target_has(unit, unit.intern(kept.items, kept.count),
                              Unit::string_of(current), scope->in_core) &&
                   all_hold;
        expect(TokenKind::String);
        if (!take(TokenKind::Comma))
            break;
    }
    expect(TokenKind::RightParenthesis);
    return all_hold;
}

/* reference.cfg.predicate */
bool Parser::configuration()
{
    /* (a macro's fragment) */
    if (take(TokenKind::OpenGroup)) {
        const bool holds = configuration();
        expect(TokenKind::CloseGroup);
        return holds;
    }
    if (at(TokenKind::True) || at(TokenKind::False)) {
        bool holds = at(TokenKind::True);
        advance();
        return holds;
    }
    const Location where = current.at;
    Name name = identifier();
    gate_condition(where, name);
    if (take(TokenKind::Equal)) {
        /* (a macro's $value:literal) */
        const bool is_group = take(TokenKind::OpenGroup);
        const char *text = static_cast<const char *>(
            static_cast<const void *>(current.literal->text.items));
        bool holds =
            at(TokenKind::String) &&
            (target_has(unit, name, {text, current.literal->text.count},
                        scope->in_core) ||
             (scope->in_core &&
              library_has(unit, *scope, name,
                          {text, current.literal->text.count})) ||
             (!scope->in_core &&
              is_given(*scope->root(), name,
                       {text, current.literal->text.count}, true)));
        expect(TokenKind::String);
        if (is_group)
            expect(TokenKind::CloseGroup);
        return holds;
    }
    if (!at(TokenKind::LeftParenthesis)) {
        const Checks &checks = unit.checks_of(*scope);
        if (unit.is_named(name, "debug_assertions"))
            return checks.has_debug_assertions &&
                   (!scope->in_core || !unit.has_newer_library);
        if (unit.is_named(name, "overflow_checks"))
            return checks.overflow;
        if (unit.is_named(name, "ub_checks") && !scope->in_core)
            return checks.misuse;
        if (unit.is_named(name, "unix"))
            return target_has(unit, unit.intern("target_family"), "unix",
                              false);
        if (unit.is_named(name, "windows"))
            return target_has(unit, unit.intern("target_family"), "windows",
                              false);
        /* (whether it has any) */
        if (unit.is_named(name, "target_has_atomic") ||
            unit.is_named(name, "target_has_atomic_load_store"))
            return true;
        /* (glibc's sinf128, and its like) */
        if (unit.is_named(name, "target_has_reliable_f128_math"))
            return target_has(unit, unit.intern("target_os"), "linux", false);
        if (unit.is_named(name, "target_has_reliable_f128") ||
            unit.is_named(name, "target_has_reliable_f16") ||
            unit.is_named(name, "target_has_reliable_f16_math"))
            return true;
        if (scope->in_core)
            return library_has(unit, *scope, name, {});
        return is_given(*scope->root(), name, {}, false);
    }
    advance();
    if (unit.is_named(name, "version")) {
        const bool holds = is_version_since(Unit::string_of(current));
        expect(TokenKind::String);
        expect(TokenKind::RightParenthesis);
        return holds;
    }
    if (unit.is_named(name, "target")) {
        gate(where, "cfg_target_compact",
             "compact `cfg(target(..))` is experimental and subject to change");
        return target_configuration();
    }
    depth++;
    if (is_too_deep()) {
        unsupported("a condition nested this deep");
        depth--;
        return false;
    }
    bool all_hold = true, one_holds = false;
    while (!at(TokenKind::RightParenthesis) && !at(TokenKind::End)) {
        bool holds = configuration();
        all_hold = all_hold && holds;
        one_holds = one_holds || holds;
        if (!take(TokenKind::Comma))
            break;
    }
    expect(TokenKind::RightParenthesis);
    depth--;
    if (unit.is_named(name, "all"))
        return all_hold;
    if (unit.is_named(name, "any"))
        return one_holds;
    if (!unit.is_named(name, "not"))
        fail("`all`, `any` or `not`");
    return !one_holds;
}

/* the tokens of an item that is left out: up to its ; or } */
void Parser::skip_item()
{
    while (at(TokenKind::Pub) || at(TokenKind::LeftParenthesis)) {
        if (take(TokenKind::LeftParenthesis))
            while (!at(TokenKind::RightParenthesis) && !at(TokenKind::End))
                advance();
        advance();
    }
    TokenKind after = ahead(1).kind;
    bool needs_semicolon =
        at(TokenKind::Use) || at(TokenKind::Static) || at(TokenKind::Type) ||
        (at(TokenKind::Const) && after != TokenKind::Fn &&
         after != TokenKind::LeftBrace && after != TokenKind::Unsafe &&
         after != TokenKind::Extern && after != TokenKind::Impl &&
         after != TokenKind::Trait && ahead(2).kind != TokenKind::Trait &&
         ahead(2).kind != TokenKind::Fn && ahead(2).kind != TokenKind::Unsafe);
    uint32_t open = 0, fragments = 0;
    while (!at(TokenKind::End)) {
        bool closes = at(TokenKind::RightBrace);
        if (at(TokenKind::OpenGroup))
            fragments++;
        else if (at(TokenKind::CloseGroup) && fragments)
            fragments--;
        if (at(TokenKind::LeftBrace) || at(TokenKind::LeftParenthesis) ||
            at(TokenKind::LeftBracket)) {
            open++;
        } else if (closes || at(TokenKind::RightParenthesis) ||
                   at(TokenKind::RightBracket)) {
            if (!open)
                return;
            open--;
        }
        bool ends = at(TokenKind::Semicolon) || (closes && !needs_semicolon);
        advance();
        /* (a body that is a macro's fragment) */
        while (ends && !open && fragments && take(TokenKind::CloseGroup))
            fragments--;
        /* (`S<{ N }>` in a signature: no item begins like what follows) */
        bool goes_on =
            closes && (at(TokenKind::Greater) || at(TokenKind::ShiftRight) ||
                       at(TokenKind::Comma) || at(TokenKind::LeftBrace));
        if (ends && !open && !goes_on)
            return;
    }
}

/* ---- visibility ---- */

/* in a::b: the module of that path around this one */
Module *Parser::ancestor()
{
    Module *m = scope->nearest();
    Location where = current.at;
    bool is_first = false; /* a name is next, with no :: before it */
    if (take(TokenKind::Crate)) {
        m = m->root();
    } else if (scope->edition == 2015 &&
               (at(TokenKind::Identifier) || at(TokenKind::PathSeparator))) {
        /* reference.visibility.scoped.edition2018: from the crate's root */
        m = m->root();
        is_first = at(TokenKind::Identifier);
    } else if (!take(TokenKind::SelfValue)) {
        do {
            expect(TokenKind::Super);
            if (m->parent)
                m = m->parent->nearest();
        } while (at(TokenKind::PathSeparator) &&
                 ahead(1).kind == TokenKind::Super &&
                 take(TokenKind::PathSeparator));
    }
    while (is_first || take(TokenKind::PathSeparator)) {
        is_first = false;
        Name name = identifier();
        Module *inner = scope->nearest();
        while (inner && (inner->parent != m || inner->name != name))
            inner = inner->parent;
        if (!inner && matching)
            continue;
        if (!inner) {
            unit.error(where, "E0742",
                       "visibilities can only be restricted to ancestor "
                       "modules");
            return m;
        }
        m = inner;
    }
    return m;
}

Visibility Parser::visibility()
{
    if (at(TokenKind::OpenGroup) && ahead(1).kind == TokenKind::CloseGroup)
        skip_tree();
    if (!take(TokenKind::Pub))
        return {.in = scope->nearest()};
    /* (`struct S(pub (A, B));`: a tuple's) */
    TokenKind after = ahead(1).kind;
    bool is_simple = after == TokenKind::Crate ||
                     after == TokenKind::SelfValue || after == TokenKind::Super;
    if (!at(TokenKind::LeftParenthesis) ||
        (after != TokenKind::In &&
         (!is_simple || ahead(2).kind != TokenKind::RightParenthesis)))
        return {};
    advance();
    if (take(TokenKind::In) && matching) {
        path(true);
        expect(TokenKind::RightParenthesis);
        return {};
    }
    Visibility v{.in = ancestor()};
    expect(TokenKind::RightParenthesis);
    return v;
}

/* unsafe impl A, unsafe extern "C" { } and so on */
bool Parser::at_nameless_item() const
{
    uint32_t next = 0;
    if (at(TokenKind::Unsafe))
        next++;
    const TokenKind is = ahead(next).kind;
    if (is == TokenKind::Impl)
        return ahead(next + 1).kind != TokenKind::LeftParenthesis;
    return is == TokenKind::Extern &&
           behind_convention(next + 1) == TokenKind::LeftBrace;
}

/* what is as visible as its trait */
void Parser::refuse_visibility()
{
    if (at(TokenKind::Pub))
        refuse(current.at, "E0449",
               "visibility qualifiers are not permitted here");
}

/* ---- generics ---- */

/* for<'a, 'b> */
bool Parser::higher_ranked()
{
    last_binder = {};
    if (!at(TokenKind::For))
        return false;
    advance();
    const Generics made = generics();
    for (const Generic &g : made)
        gate(g.at, "non_lifetime_binders",
             "only lifetime parameters can be used in this context");
    last_binder = made.lifetimes;
    return !made.empty();
}

/* `use<'a, T>` among the bounds of an `impl A`, which has all of them here */
void Parser::captured_generics()
{
    advance();
    has_captures = true;
    OwnedArray<Lifetime> found;
    expect(TokenKind::Less);
    while (!at(TokenKind::Greater) && !at(TokenKind::ShiftRight) &&
           !at(TokenKind::End)) {
        if (at(TokenKind::Lifetime))
            found.push_back(lifetime());
        else if (!take(TokenKind::SelfType))
            identifier();
        if (!take(TokenKind::Comma))
            break;
    }
    if (!take_greater())
        fail(">");
    captured_lifetimes = unit.pool.list(found);
}

/* `[const] A`, `const A`: A's functions may be called in constants */
Constness Parser::constant_bound()
{
    if (at(TokenKind::LeftBracket) && ahead(1).kind == TokenKind::Const) {
        gate(current.at, "const_trait_impl",
             "const trait impls are experimental");
        if (!allows_conditional && !matching)
            conditional.push_back(current.at);
        advance();
        advance();
        expect(TokenKind::RightBracket);
        return Constness::Maybe;
    }
    Constness found = Constness::Never;
    if (at(TokenKind::Const)) {
        gate(current.at, "const_trait_impl",
             "const trait impls are experimental");
        found = Constness::Always;
    }
    take(TokenKind::Const);
    /* `async Fn()`: AsyncFn() */
    if (at(TokenKind::Async))
        gate(current.at, "async_trait_bounds",
             "`async` trait bounds are unstable");
    if (take(TokenKind::Async))
        is_async_bound = true;
    return found;
}

void Parser::refuse_polarity(Location starts, Constness constness)
{
    if (!at(TokenKind::Question) && !at(TokenKind::Not))
        return;
    std::string_view what = "`const` trait not allowed with `";
    if (constness == Constness::Maybe)
        what = "`[const]` trait not allowed with `";
    refuse(
        starts, nullptr,
        unit.joined(what, unit.text_at(current), "` trait polarity modifier"));
}

/* those from `first` on that nothing is conditional for */
void Parser::refuse_conditional(uint32_t first)
{
    for (uint32_t i = first; i < conditional.size(); i++)
        refuse(conditional[i], nullptr, "`[const]` is not allowed here");
    conditional.resize(first);
}

/* Fn, FnMut or FnOnce as the trait of async closures */
void Parser::make_async(Path &p)
{
    PathSegment &last = p.segments[p.segments.count - 1];
    OwnedArray<char> name;
    for (const char c : std::string_view("Async"))
        name.push_back(c);
    for (const char c :
         std::string_view(unit.text_of(last.name),
                          static_cast<size_t>(unit.length_of(last.name))))
        name.push_back(c);
    const List<char> kept = unit.pool.list(name);
    last.name = unit.intern(kept.items, kept.count);
}

/* past the + between two bounds: `A += ()` has one too */
bool Parser::goes_on_with_bounds()
{
    if (!at(TokenKind::PlusEqual))
        return take(TokenKind::Plus);
    split(TokenKind::Equal);
    return true;
}

/* A + B + 'a, after the colon.  The lifetimes are in bound_lifetimes then,
   and what `use<>` says in captured_lifetimes */
void Parser::bounds(List<Path *> &out, bool &may_be_unsized)
{
    OwnedArray<Path *> found;
    OwnedArray<Lifetime> outlives;
    bool captures = false;
    List<Lifetime> captured;
    for (Path *p : out)
        found.push_back(p);
    bool goes_on = true;
    while (goes_on) {
        if (at(TokenKind::Lifetime)) {
            outlives.push_back(lifetime());
            if (!goes_on_with_bounds())
                break;
            continue;
        }
        if (take(TokenKind::Question)) { /* ?Sized */
            path(false);
            may_be_unsized = true;
            if (!goes_on_with_bounds())
                break;
            continue;
        }
        if (at(TokenKind::LeftBrace) || at(TokenKind::Comma) ||
            at(TokenKind::Equal) || at(TokenKind::Greater) ||
            at(TokenKind::Semicolon))
            break;
        /* (`impl &`: a macro's type is the `impl` alone, and a later token of
           the rule is not there) */
        if (matching &&
            (at(TokenKind::And) || at(TokenKind::End) || closes(current.kind) ||
             (at(TokenKind::OpenGroup) && current.fragment != Fragment::Path) ||
             (at(TokenKind::LeftBracket) && ahead(1).kind != TokenKind::Const)))
            break;
        if (at(TokenKind::Use)) {
            captured_generics();
            captures = true;
            captured = captured_lifetimes;
            if (!goes_on_with_bounds())
                break;
            continue;
        }
        bool is_wrapped = take(TokenKind::LeftParenthesis);
        const bool is_of_types = higher_ranked();
        const List<LifetimeParameter> binder = last_binder;
        const Location starts = current.at;
        const Constness constness = constant_bound();
        if (constness != Constness::Never)
            refuse_polarity(starts, constness);
        if (take(TokenKind::Question)) {
            path(false);
            may_be_unsized = true;
            if (is_wrapped)
                expect(TokenKind::RightParenthesis);
            goes_on = goes_on_with_bounds();
            continue;
        }
        /* (negative_bounds: what must not be there is not looked for) */
        const bool is_negative = take(TokenKind::Not);
        if (is_negative && !unit.has_feature(*scope->root(), "negative_bounds"))
            refuse(starts, nullptr, "negative bounds are not supported");
        const List<LifetimeParameter> outer_binder = around_bound;
        around_bound = both_binders(outer_binder, binder);
        Path *bound = path(false);
        around_bound = outer_binder;
        bound->binder = binder;
        bound->constness = constness;
        /* (non_lifetime_binders: nor what holds for every type) */
        if (is_negative || is_of_types)
            bound = nullptr;
        if (is_async_bound && bound && !failed)
            make_async(*bound);
        is_async_bound = false;
        /* (what need not have a size known now, or none ever) */
        if (!failed && bound &&
            (scope->in_core || scope->root()->has_own_core ||
             unit.has_feature(*scope->root(), "sized_hierarchy")) &&
            (unit.is_named(bound->last().name, "PointeeSized") ||
             unit.is_named(bound->last().name, "MetaSized"))) {
            may_be_unsized = true;
            name_in_passing(bound->segments[0].name);
        } else if (bound)
            found.push_back(bound);
        if (is_wrapped)
            expect(TokenKind::RightParenthesis);
        goes_on = goes_on_with_bounds();
    }
    out = unit.pool.list(found);
    bound_lifetimes = unit.pool.list(outlives);
    has_captures = captures;
    captured_lifetimes = captured;
}

/* the bounds of t, those on its associated types as predicates */
void Parser::bounds_of(TypeSyntax *t, List<Path *> &out, bool &may_be_unsized,
                       OwnedArray<Predicate> &predicates)
{
    OwnedArray<Predicate> *outer_associated = of_associated;
    TypeSyntax *outer_bounded = bounded_type;
    of_associated = &predicates;
    bounded_type = t;
    bounds(out, may_be_unsized);
    of_associated = outer_associated;
    bounded_type = outer_bounded;
}

/* both binders' lifetimes: what is made of a bound is outside of them */
List<LifetimeParameter>
Parser::both_binders(const List<LifetimeParameter> &around,
                     const List<LifetimeParameter> &inner)
{
    if (around.empty())
        return inner;
    OwnedArray<LifetimeParameter> all;
    for (const List<LifetimeParameter> *of : {&around, &inner})
        for (const LifetimeParameter &p : *of)
            all.push_back(p);
    return unit.pool.list(all);
}

/* t's bounds as one more predicate, before those on its associated types,
   which need it */
void Parser::predicate_of(TypeSyntax *t, OwnedArray<Predicate> &out)
{
    const uint32_t which = out.size();
    out.push_back({.type = t, .binder = around_bound});
    bool unused = false;
    List<Path *> found;
    bounds_of(t, found, unused, out);
    out[which].bounds = found;
    out[which].outlives = bound_lifetimes;
}

/* whether t is the name of one of `of`, a lifetime or a type */
template <class T>
static bool is_named_in(const T &of, TokenKind kind, const Token &t)
{
    bool found = false;
    for (const auto &one : of)
        found = found || (t.kind == kind && t.name == one.name);
    return found;
}

/* reference.items.generics.const.type: the type of g, whose tokens are those
   from `from` on, names no other parameter */
void Parser::refuse_dependent(
    Generic &g, uint32_t from, const OwnedArray<Generic> &before,
    const OwnedArray<LifetimeParameter> &lifetimes_before)
{
    if (matching ||
        unit.has_feature(*scope->root(), "generic_const_parameter_types"))
        return;
    const Token *dependent = nullptr;
    for (uint32_t n = from; n < position && !dependent; n++) {
        const Token &t = tokens[n];
        if (n > from && tokens[n - 1].kind == TokenKind::PathSeparator)
            continue;
        constexpr auto named = TokenKind::Identifier;
        constexpr auto lifetime_kind = TokenKind::Lifetime;
        const Generics *around = generics_around;
        if ((t.kind == named && t.name == g.name) ||
            is_named_in(before, named, t) ||
            is_named_in(lifetimes_before, lifetime_kind, t) ||
            (around && (is_named_in(*around, named, t) ||
                        is_named_in(around->lifetimes, lifetime_kind, t))))
            dependent = &t;
    }
    if (!dependent)
        return;
    unit.error(dependent->at, "E0770",
               "the type of const parameters must not depend on other generic "
               "parameters");
    if (!scope->root()->has_structural_constants &&
        (g.constant->kind == TypeSyntax::Kind::Array ||
         g.constant->kind == TypeSyntax::Kind::Function))
        unit.error(g.constant->at, nullptr,
                   "this type is forbidden as the type of a const generic "
                   "parameter");
    /* (any) */
    g.constant = unit.pool.make<TypeSyntax>();
    g.constant->at = dependent->at;
    g.constant->is_wrong = true;
    g.is_dependent = false;
}

Generics Parser::generics()
{
    OwnedArray<Generic> found;
    OwnedArray<LifetimeParameter> of_life;
    OwnedArray<Predicate> predicates;
    Generics made;
    bool is_misplaced = false;
    if (!take(TokenKind::Less))
        return {};
    while (!at(TokenKind::Greater) && !at(TokenKind::End)) {
        const Attributes given = attributes(Around::Generic);
        const bool is_pointee = given.is_pointee;
        if (at(TokenKind::Lifetime)) {
            const Lifetime named = lifetime();
            LifetimeParameter p{.name = named.name,
                                .at = named.at,
                                .may_dangle = given.may_dangle};
            if (take(TokenKind::Colon))
                p.bounds = lifetimes();
            if (!found.empty() && !is_misplaced && !given.is_left_out) {
                unit.error(named.at, nullptr,
                           "lifetime parameters must be declared prior to type "
                           "and const parameters");
                is_misplaced = true;
                made.is_wrong = true;
            }
            if (!given.is_left_out)
                of_life.push_back(p);
        } else if (take(TokenKind::Const)) {
            Generic g;
            g.at = current.at;
            g.name = identifier();
            expect(TokenKind::Colon);
            const uint32_t from = position;
            g.constant = type_in("const types");
            for (uint32_t n = from; n < position; n++)
                for (const Generic &other : found)
                    g.is_dependent = g.is_dependent ||
                                     (tokens[n].kind == TokenKind::Identifier &&
                                      tokens[n].name == other.name);
            refuse_dependent(g, from, found, of_life);
            if (take(TokenKind::Equal))
                g.standard = generic_argument();
            if (!given.is_left_out)
                found.push_back(g);
        } else {
            Generic g{.may_be_unsized = scope->root()->has_no_implicit_bounds};
            g.at = current.at;
            g.is_pointee = is_pointee;
            g.unstable = given.stability.feature;
            g.may_dangle = given.may_dangle;
            g.name = identifier();
            if (take(TokenKind::Colon)) {
                bounds_of(named_type(g.name, g.at), g.bounds, g.may_be_unsized,
                          predicates);
                g.outlives = bound_lifetimes;
            }
            if (take(TokenKind::Equal))
                g.standard = type_in("generic parameter defaults");
            if (!given.is_left_out)
                found.push_back(g);
        }
        if (!take(TokenKind::Comma))
            break;
    }
    if (!take_greater())
        fail(">");
    for (size_t i = 0; i < found.size(); i++)
        for (size_t k = 0; k < i; k++)
            if (found[i].name == found[k].name &&
                unit.site(found[i].at.expansion) ==
                    unit.site(found[k].at.expansion)) {
                made.is_wrong = true;
                unit.error(found[i].at, "E0403",
                           "the name `%.*s` is already used for a generic "
                           "parameter",
                           unit.length_of(found[i].name),
                           unit.text_of(found[i].name));
            }
    static_cast<List<Generic> &>(made) = unit.pool.list(found);
    made.lifetimes = unit.pool.list(of_life);
    made.predicates = unit.pool.list(predicates);
    return made;
}

/* whether what is behind the attributes here is a lifetime */
bool Parser::is_lifetime_predicate()
{
    const Stream before = here();
    attributes();
    const bool is_one = at(TokenKind::Lifetime);
    go_back(before);
    return is_one;
}

/* where T: A, Vec<T>: B, ...: the bounds added to T's, or of a type */
void Parser::where_clause(Generics &of)
{
    if (!take(TokenKind::Where))
        return;
    OwnedArray<Predicate> predicates;
    OwnedArray<LifetimeParameter> orders;
    for (const LifetimeParameter &p : of.orders)
        orders.push_back(p);
    for (const Predicate &p : of.predicates)
        predicates.push_back(p);
    while (!at(TokenKind::LeftBrace) && !at(TokenKind::Semicolon) &&
           !at(TokenKind::Equal) &&
           (!at(TokenKind::OpenGroup) || current.fragment != Fragment::Block) &&
           !at(TokenKind::End)) {
        if ((at(TokenKind::Hash) || at(TokenKind::Lifetime)) &&
            is_lifetime_predicate()) {
            const bool is_left_out = attributes(Around::Predicate).is_left_out;
            const Lifetime named = lifetime();
            expect(TokenKind::Colon);
            const List<Lifetime> outlived = lifetimes();
            if (!is_left_out)
                orders.push_back(
                    {.name = named.name, .at = named.at, .bounds = outlived});
            if (!take(TokenKind::Comma))
                break;
            continue;
        }
        if (at(TokenKind::Hash))
            gate(current.at, "where_clause_attrs",
                 "attributes in `where` clause are unstable");
        if (at(TokenKind::Hash) && unit.is_named(ahead(2).name, "doc") &&
            !matching)
            refuse(current.at, nullptr,
                   "most attributes are not supported in `where` clauses");
        const bool is_left_out = attributes(Around::Predicate).is_left_out;
        const bool has_binder = at(TokenKind::For);
        const bool is_of_types = higher_ranked();
        const List<LifetimeParameter> binder = last_binder;
        const List<LifetimeParameter> outer_binder = around_bound;
        around_bound = binder;
        if (is_of_types || is_left_out) {
            OwnedArray<Predicate> unused;
            TypeSyntax *subject = type_in("bounds");
            expect(TokenKind::Colon);
            predicate_of(subject, unused);
            around_bound = outer_binder;
            if (!take(TokenKind::Comma))
                break;
            continue;
        }
        Generic *named = nullptr;
        if (!has_binder && at(TokenKind::Identifier) &&
            ahead(1).kind == TokenKind::Colon)
            for (Generic &g : of)
                if (g.name == current.name)
                    named = &g;
        if (named) {
            advance();
            advance();
            bounds_of(named_type(named->name, named->at), named->bounds,
                      named->may_be_unsized, predicates);
            OwnedArray<Lifetime> outlives;
            for (const Lifetime &before : named->outlives)
                outlives.push_back(before);
            for (const Lifetime &more : bound_lifetimes)
                outlives.push_back(more);
            named->outlives = unit.pool.list(outlives);
        } else {
            TypeSyntax *subject = type_in("bounds");
            expect(TokenKind::Colon);
            /* (what a function of T's gives is known where it is called) */
            if (subject->kind == TypeSyntax::Kind::Path &&
                subject->path->last().names_result) {
                List<Path *> of_result;
                bool unused = false;
                bounds(of_result, unused);
            } else {
                const uint32_t which = predicates.size();
                predicate_of(subject, predicates);
                predicates[which].has_binder = has_binder;
                predicates[which].binder = binder;
            }
        }
        around_bound = outer_binder;
        if (!take(TokenKind::Comma))
            break;
    }
    of.orders = unit.pool.list(orders);
    of.predicates = unit.pool.list(predicates);
}

/* ---- functions ---- */

/* self, mut self, &self, &'a mut self, self: T */
void Parser::self_parameter(OwnedArray<Parameter> &out)
{
    Parameter p;
    p.pattern = unit.pool.make<Pattern>();
    p.pattern->kind = Pattern::Kind::Binding;
    p.pattern->at = current.at;
    auto *self_type = unit.pool.make<TypeSyntax>();
    self_type->kind = TypeSyntax::Kind::Path;
    self_type->at = current.at;
    self_type->path = unit.pool.make<Path>();
    self_type->path->at = current.at;
    self_type->path->scope = scope;
    PathSegment s{.name = unit.intern("Self"), .at = current.at};
    self_type->path->segments = unit.pool.list(&s, 1);
    p.type = self_type;
    if (take(TokenKind::And)) {
        const Lifetime of = lifetime();
        p.type = unit.pool.make<TypeSyntax>();
        p.type->lifetime = of;
        p.type->kind = TypeSyntax::Kind::Reference;
        p.type->at = self_type->at;
        p.type->element = self_type;
        p.type->is_mutable = take(TokenKind::Mut);
    } else {
        p.pattern->is_mutable = take(TokenKind::Mut);
    }
    p.pattern->name = unit.intern("self");
    p.pattern->name_at = current.at;
    expect(TokenKind::SelfValue);
    if (take(TokenKind::Colon))
        p.type = type_in(nullptr);
    out.push_back(p);
}

/* f: one that is no method.  Nothing more is said of its `self`'s type */
void Parser::misplaced_self(const Function &f)
{
    unit.error(f.at, nullptr,
               "`self` parameter is only allowed in associated functions");
    if (f.parameters.empty() || !f.parameters[0].type)
        return;
    TypeSyntax *type = f.parameters[0].type;
    if (type->kind == TypeSyntax::Kind::Reference)
        type = type->element;
    type->kind = TypeSyntax::Kind::Inferred;
    type->is_wrong = true;
}

/* reference.items.traits.params.edition2018: until then a trait's functions
   may leave out the names */
bool Parser::at_named_parameter() const
{
    /* (`fn f($t)`: what was given for $t is as the rule that it is in) */
    Location where = current.at;
    if (position && tokens[position - 1].at.expansion > where.expansion)
        where = tokens[position - 1].at;
    if (unit.edition_at(where, *scope) >= 2018)
        return true;
    uint32_t n = 0;
    while (ahead(n).kind == TokenKind::And ||
           ahead(n).kind == TokenKind::AndAnd)
        n++;
    if (ahead(n).kind == TokenKind::Mut)
        n++;
    /* (a tuple: a pattern if a colon is behind it) */
    if (opens(ahead(n).kind))
        return tokens[std::min(closing(position + n) + 1, tokens.count - 1)]
                   .kind == TokenKind::Colon;
    return ahead(n + 1).kind == TokenKind::Colon;
}

void Parser::function_parameters(Function *f)
{
    OwnedArray<Parameter> parameters;
    const Stream open = here();
    expect(TokenKind::LeftParenthesis);
    const bool is_open = !failed;
    /* (#[a] self) */
    bool has_attributes = at(TokenKind::Hash), is_first_out = false;
    if (has_attributes)
        is_first_out = attributes(Around::Parameter).is_left_out;
    uint32_t n = 0;
    if (at(TokenKind::And)) {
        n = 1;
        if (ahead(n).kind == TokenKind::Lifetime)
            n++;
    }
    if (ahead(n).kind == TokenKind::Mut)
        n++;
    if (ahead(n).kind == TokenKind::SelfValue) {
        self_parameter(parameters);
        f->has_self = true;
        if (!at(TokenKind::RightParenthesis))
            expect(TokenKind::Comma);
        has_attributes = false;
    }
    while (!at(TokenKind::RightParenthesis) && !at(TokenKind::End)) {
        bool is_left_out = is_first_out;
        const Generics before = f->generics;
        if (!has_attributes)
            is_left_out = attributes(Around::Parameter).is_left_out;
        has_attributes = false;
        if (take(TokenKind::DotDotDot)) {
            f->is_variadic = !is_left_out;
            break;
        }
        Parameter p;
        if (is_of_trait && !at_named_parameter()) {
            p.pattern = unit.pool.make<Pattern>();
            p.pattern->at = current.at;
        } else {
            pattern_place.keeps_alternatives = true;
            p.pattern = pattern();
            expect(TokenKind::Colon);
        }
        if (take(TokenKind::DotDotDot)) {
            f->is_variadic = !is_left_out;
            f->rest = p.pattern;
            take(TokenKind::Comma);
            break;
        }
        p.type = type_in(in_foreign("`extern fn` parameters"));
        /* (an `impl A` of it is no parameter either) */
        if (is_left_out)
            f->generics = before;
        if (!is_left_out && !failed)
            parameters.push_back(p);
        if (!list_goes_on(TokenKind::RightParenthesis))
            break;
    }
    expect(TokenKind::RightParenthesis);
    if (is_open)
        f->is_unfinished = resume_behind(open);
    f->parameters = unit.pool.list(parameters);
}

/* reference.items.fn.c-variadic: f, which is not `extern "C"`, or async */
void Parser::refuse_rest(Function &f, Location where, Name convention)
{
    const uint32_t errors = unit.errors;
    if (f.coroutine != Coroutine::None)
        unit.error(f.at, nullptr,
                   "functions cannot be both `async` and C-variadic");
    if (!convention)
        unit.error(where, nullptr,
                   "`...` is not supported for non-extern functions");
    else if (!unit.is_named(convention, "C") &&
             !unit.is_named(convention, "C-unwind") &&
             !unit.is_named(convention, "sysv64") &&
             !unit.is_named(convention, "win64") &&
             !unit.is_named(convention, "efiapi"))
        unit.error(where, nullptr,
                   "`...` is not supported for `extern \"%.*s\"` functions",
                   unit.length_of(convention), unit.text_of(convention));
    f.is_rest_refused = unit.errors != errors;
}

/* let mut ap: VaList = the arguments behind the named ones */
void Parser::begin_list(Block &into, const Function &f)
{
    static constexpr auto starts =
        std::to_array<const char *>({"__library", "__start_list"});
    static constexpr auto list = std::to_array<const char *>({"ffi", "VaList"});
    const Location at = f.rest->at;
    auto *annotation = unit.pool.make<TypeSyntax>();
    annotation->kind = TypeSyntax::Kind::Path;
    annotation->at = at;
    annotation->path =
        library_path(at, {list.data(), list.data() + list.size()});
    if (f.is_rest_refused) {
        annotation->kind = TypeSyntax::Kind::Inferred;
        annotation->is_wrong = true;
    }
    Expression *call = make(Expression::Kind::Call, at);
    call->left = make(Expression::Kind::Path, at);
    call->left->path =
        library_path(at, {starts.data(), starts.data() + starts.size()});
    OwnedArray<Statement> statements;
    statements.push_back({.pattern = f.rest,
                          .annotation = annotation,
                          .value = call,
                          .has_semicolon = true,
                          .at = at});
    for (const Statement &s : into.statements)
        statements.push_back(s);
    into.statements = unit.pool.list(statements);
}

void Parser::refuse_async(std::string_view what)
{
    if (are_constant && coroutine_next == Coroutine::Async)
        refuse(current.at, nullptr, what);
}

/* const, unsafe and extern "..." before `fn` */
void Parser::function_qualifiers(Function *f)
{
    convention_name = {};
    f->is_constant = take(TokenKind::Const);
    coroutine_next = coroutine_word();
    f->is_unsafe = take(TokenKind::Unsafe);
    if (!take(TokenKind::Extern))
        return;
    const Convention convention = calling_convention();
    f->is_c = convention.is_c;
    f->is_unwinding = convention.is_unwinding;
}

/* the token n ahead, or the one behind a calling convention there */
TokenKind Parser::behind_convention(uint32_t n) const
{
    if (ahead(n).kind == TokenKind::OpenGroup)
        n = closing(position + n) - position + 1;
    else if (ahead(n).kind == TokenKind::String)
        n++;
    return ahead(n).kind;
}

/* the "..." behind `extern` */
Convention Parser::calling_convention()
{
    /* (a macro's $abi:literal) */
    if (at(TokenKind::OpenGroup) && ahead(1).kind == TokenKind::String) {
        advance();
        const Convention made = calling_convention();
        expect(TokenKind::CloseGroup);
        return made;
    }
    convention_name = unit.intern("C");
    if (!at(TokenKind::String))
        return {.is_c = true};
    refuse_string_suffix();
    if (current.suffix || current.is_wrong) {
        advance();
        return {.is_c = true};
    }
    std::string_view name = unit.string_of(current);
    convention_name =
        unit.intern(unit.pool.text(name.data(), name.size(), "", 0, ""));
    const bool is_unwinding = name.ends_with("-unwind");
    if (is_unwinding)
        name.remove_suffix(strlen("-unwind"));
    gate_convention(current.at, unit.intern(name));
    /* (the Fn traits' own, "rust-call": their calls are not made by it) */
    const bool is_rust =
        (name == "Rust" && !is_unwinding) || name.starts_with("rust-");
    const bool is_windows = unit.target == pp::PpWin64;
    const bool is_own =
        name == "C" || name == "cdecl" || name == "llvm-intrinsic" ||
        (name == "system" && !is_windows) ||
        (name == "sysv64" && !is_windows && unit.architecture() == "x86_64");
    if (!is_rust && !is_own)
        unsupported("this calling convention");
    advance();
    return {.is_c = !is_rust, .is_unwinding = is_unwinding};
}

/* f has a semicolon for a body, which only a trait's and a foreign one may have:
   said once, and what calls f is checked all the same */
void Parser::refuse_bodiless(Function *f, const char *text)
{
    unit.error(f->at, nullptr, "%s", text);
    static constexpr auto never = std::to_array<TokenKind>(
        {TokenKind::LeftBrace, TokenKind::Loop, TokenKind::LeftBrace,
         TokenKind::RightBrace, TokenKind::RightBrace, TokenKind::End});
    OwnedArray<Token> made;
    for (const TokenKind kind : never)
        made.push_back({.kind = kind, .at = f->at});
    f->body = unit.pool.make<Block>();
    read_later({.into = f->body, .function = f});
    bodies.back().tokens = unit.pool.list(made);
    bodies.back().position = 0;
}

/* from `fn` on */
Function *Parser::function(bool in_block)
{
    auto *f = unit.pool.make<Function>();
    f->module = scope;
    const Contract given = clauses;
    clauses = {};
    const Name convention = convention_name;
    expect(TokenKind::Fn);
    f->at = current.at;
    f->name = identifier();
    f->generics = generics();
    /* (it may be in a constant of a type) */
    Function *const around = std::exchange(impl_of, f);
    OwnedArray<TypeSyntax *> *const outer_opaques =
        std::exchange(opaques, nullptr);
    const char *const was_in = std::exchange(no_impl_in, nullptr);
    const bool was_nested = std::exchange(is_nested_impl, false);
    function_parameters(f);
    OwnedArray<TypeSyntax *> found;
    opaques = &found;
    f->coroutine = coroutine_next;
    coroutine_next = Coroutine::None;
    if (take(TokenKind::Arrow)) {
        f->result = type_in(in_foreign("`extern fn` return types"));
    }
    if (f->rest && !is_foreign)
        refuse_rest(*f, f->rest->at, convention);
    if (f->coroutine != Coroutine::None)
        returns_coroutine(f, found);
    f->opaques = unit.pool.list(found);
    opaques = outer_opaques;
    impl_of = around;
    no_impl_in = was_in;
    is_nested_impl = was_nested;
    where_clause(f->generics);
    if ((in_block || matching) && take(TokenKind::Semicolon))
        return f;
    if (at(TokenKind::Semicolon)) {
        clauses = given;
        const char *text = "free function without a body";
        if (is_in_impl)
            text = "associated function in `impl` without body";
        refuse_bodiless(f, text);
        advance();
        return f;
    }
    clauses = given;
    Contract contract;
    written_contract(contract);
    if (!at(TokenKind::LeftBrace) && !at(TokenKind::OpenGroup)) {
        fail("{");
        return f;
    }
    f->body = unit.pool.make<Block>();
    UnreadBody later{.into = f->body, .function = f};
    if (unit.checks_of(*scope).contracts &&
        (contract[0].is_there || contract[1].is_there)) {
        auto *kept = unit.pool.make<Contract>();
        *kept = contract;
        later.contract = kept;
    }
    read_later(later);
    skip_tree();
    return f;
}

UnreadBody Parser::unread(UnreadBody made) const
{
    made.beside = beside;
    made.inside = inside;
    made.tokens = tokens;
    made.position = position;
    made.scope = scope;
    made.textual = textual;
    made.nested = nested;
    made.expansions = expansions;
    made.depth = depth;
    made.allows_overflow = allows_overflow;
    return made;
}

void Parser::read_later(UnreadBody made)
{
    if (made.kind != UnreadBody::Kind::Items)
        made.place = unit.place_body(body_place, current.at);
    bodies.push_back(unread(made));
}

/* c's value, up to the semicolon: read later if it calls a macro, and if it is
   long, as it may not be used (is_read_late) */
void Parser::value_of(Constant *c)
{
    constexpr uint32_t most = 8;
    const uint32_t from = position;
    bool calls = false;
    while (!at(TokenKind::Semicolon) && !at(TokenKind::End) &&
           !at(TokenKind::Where) && (!c->is_block || position == from)) {
        const uint32_t before = position;
        skip_tree();
        for (uint32_t i = before; i + 1 < position; i++)
            calls = calls || (tokens[i].kind == TokenKind::Identifier &&
                              tokens[i + 1].kind == TokenKind::Not);
        calls = calls || (tokens[before].kind == TokenKind::Identifier &&
                          at(TokenKind::Not));
    }
    const uint32_t end = position;
    go_to(from);
    const bool is_long = end - from > most && !c->is_block;
    if ((!calls && !is_long) || failed) {
        const uint32_t start = position;
        c->value = expression();
        check_parentheses(start, c->value, Enclosed::Assigned);
        c->is_of_type = c->value->is_of_type;
        return;
    }
    read_later({.kind = UnreadBody::Kind::Constant, .constant = c});
    go_to(end);
}

/* whether what is here calls a macro that is not there yet */
bool Parser::calls_later_macro()
{
    const Stream before = here();
    const Path *name = path(true);
    advance();
    const bool is_there = find_macro(unit, *name, textual) ||
                          is_selection(*name) ||
                          (is_inclusion(*name) && !closes(ahead(1).kind)) ||
                          unit.is_named(name->last().name, "compile_error");
    go_back(before);
    return !is_there;
}

/* whether what m writes calls, by its name alone, a macro that is not there
   yet, or one of which that is so */
bool Parser::writes_later_macro(const MacroRules &m, uint32_t level)
{
    constexpr uint32_t deepest = 4;
    if (m.scope->in_core || level > deepest)
        return false;
    for (uint32_t n = 0; n + 2 < m.tokens.count; n++) {
        const Token &t = m.tokens[n];
        if (t.kind != TokenKind::Identifier ||
            m.tokens[n + 1].kind != TokenKind::Not ||
            !opens(m.tokens[n + 2].kind) || t.name == m.name ||
            (n && (m.tokens[n - 1].kind == TokenKind::PathSeparator ||
                   m.tokens[n - 1].kind == TokenKind::Dollar)))
            continue;
        bool is_built_in = false;
        for (const MacroRules &own : unit.built_in_macros)
            is_built_in = is_built_in || own.name == t.name;
        if (is_built_in)
            continue;
        PathSegment segment{.name = t.name, .at = t.at};
        const Path name{.at = t.at,
                        .scope = scope,
                        .segments = {.items = &segment, .count = 1}};
        const MacroRules *called = find_macro(unit, name, textual);
        if (!called || writes_later_macro(*called, level + 1))
            return true;
    }
    return false;
}

/* whether an impl or a trait is here, and a call or an attribute among its
   members is of a macro that is not there yet, or a call of one that calls
   such a macro */
bool Parser::has_later_member()
{
    const Stream before = here();
    visibility();
    while (at(TokenKind::Unsafe) || at(TokenKind::Const) || at_word("auto"))
        advance();
    if (!at(TokenKind::Impl) && !at(TokenKind::Trait)) {
        go_back(before);
        return false;
    }
    while (!at(TokenKind::LeftBrace) && !at(TokenKind::Semicolon) &&
           !at(TokenKind::End))
        skip_tree();
    bool is_later = false;
    if (at(TokenKind::LeftBrace)) {
        const uint32_t end = closing(position);
        advance();
        bool begins = true;
        while (position < end && !is_later) {
            if (begins && at_macro_call()) {
                const Stream call = here();
                const MacroRules *m = find_macro(unit, *path(true), textual);
                go_back(call);
                is_later =
                    calls_later_macro() || (m && writes_later_macro(*m, 0));
            }
            if (begins)
                is_later = is_later || has_later_derive();
            const TokenKind last = tokens[closing(position)].kind;
            begins = last == TokenKind::Semicolon ||
                     last == TokenKind::RightBrace ||
                     last == TokenKind::RightBracket;
            skip_tree();
        }
    }
    go_back(before);
    return is_later;
}

/* whether the name here of a derive(...) is of no macro yet */
bool Parser::is_later_derive()
{
    const Stream before = here();
    if (attribute_macro(MacroRule::Use::Derive)) {
        go_back(before);
        return false;
    }
    skip_library_path();
    bool is_known = !at(TokenKind::Identifier);
    for (const DeriveRow &row : derives)
        is_known = is_known || unit.is_named(current.name, row.name);
    go_back(before);
    return !is_known;
}

/* the helpers of what the attribute here derives */
void Parser::derived_helpers(OwnedArray<Name> &out)
{
    const uint32_t end = closing(position + 1);
    go_to(position + 2);
    if (at_word("derive") && ahead(1).kind == TokenKind::LeftParenthesis) {
        const uint32_t last = closing(position + 1);
        go_to(position + 2);
        while (position < last) {
            if (const MacroRules *m = attribute_macro(MacroRule::Use::Derive))
                for (const Name helper : m->helpers)
                    out.push_back(helper);
            while (position < last && !take(TokenKind::Comma))
                advance();
        }
    }
    go_to(end + 1);
}

/* whether the attribute here, behind its #[, is of no macro yet, and none that
   the language has */
bool Parser::is_later_attribute(const OwnedArray<Name> &helpers_here)
{
    if (!at(TokenKind::Identifier) && !at(TokenKind::Crate) &&
        !at(TokenKind::SelfValue) && !at(TokenKind::Super))
        return false;
    const Stream before = here();
    if (attribute_macro(MacroRule::Use::Attribute)) {
        go_back(before);
        return false;
    }
    if (!at(TokenKind::Identifier))
        return true;
    bool is_known = is_known_attribute(unit.text_at(current));
    for (const char *const other :
         {"cfg", "cfg_attr", "doc", "clippy", "rustfmt", "diagnostic", "miri",
          "rust_analyzer", "rustdoc"})
        is_known = is_known || at_word(other);
    for (const Name tool : scope->root()->tools)
        is_known = is_known || tool == current.name;
    for (const Name helper : helpers)
        is_known = is_known || helper == current.name;
    for (const Name helper : helpers_here)
        is_known = is_known || helper == current.name;
    return !is_known;
}

/* whether the attributes here are of, or derive, what may come later: a `use`
   behind this module may name it, of which there is a `use super::*` here */
bool Parser::has_later_derive()
{
    if (is_last || matching || scope->in_core || scope->is_block ||
        !unit.has_attribute_macros || !at(TokenKind::Hash))
        return false;
    const Stream before = here();
    OwnedArray<Name> found;
    while (at(TokenKind::Hash) && ahead(1).kind == TokenKind::LeftBracket)
        derived_helpers(found);
    /* (what comes behind a macro may call it) */
    const bool defines = at_word("macro_rules");
    go_back(before);
    if (defines)
        return false;
    bool is_later = false;
    while (at(TokenKind::Hash) && ahead(1).kind == TokenKind::LeftBracket &&
           !is_later) {
        const uint32_t end = closing(position + 1);
        go_to(position + 2);
        is_later = is_later_attribute(found);
        while (position < end && !is_later) {
            const bool is_derive = at_word("derive") &&
                                   ahead(1).kind == TokenKind::LeftParenthesis;
            advance();
            if (!is_derive)
                continue;
            const uint32_t last = closing(position);
            advance();
            while (position < last && !is_later) {
                is_later = is_later_derive();
                while (position < last && !take(TokenKind::Comma))
                    advance();
            }
        }
        advance();
    }
    go_back(before);
    return is_later;
}

/* a call whose macro is not there yet: past it */
bool Parser::is_for_later()
{
    if (is_last || matching)
        return false;
    if (!calls_later_macro())
        return false;
    read_later({.kind = UnreadBody::Kind::Items});
    while (!at(TokenKind::Not))
        advance();
    advance();
    const bool needs_semicolon = !at(TokenKind::LeftBrace);
    skip_tree();
    if (needs_semicolon)
        expect(TokenKind::Semicolon);
    return true;
}

/* f, one of core's that the compiler makes: a function of C's library, or one
   that lowering knows.  A body that it has is what it does when it is none */
void Parser::make_intrinsic(Function &f)
{
    f.intrinsic = intrinsic_named(unit, f.name);
    std::string_view suffix;
    const std::string_view in_c = library_function(
        {unit.text_of(f.name), static_cast<size_t>(unit.length_of(f.name))},
        suffix);
    if (!in_c.empty()) {
        f.body = nullptr;
        f.is_c = true;
        f.link_name = unit.intern(unit.pool.text(
            in_c.data(), in_c.size(), suffix.data(), suffix.size(), ""));
        return;
    }
    std::string_view name{unit.text_of(f.name),
                          static_cast<size_t>(unit.length_of(f.name))};
    constexpr std::string_view simd = "simd_";
    if (name.starts_with(simd)) {
        name.remove_prefix(simd.size());
        f.lanes = lanes_named(name);
        if (f.lanes)
            f.intrinsic = Intrinsic::Lanes;
    }
    f.has_other_in_constant =
        f.body && (name == "const_allocate" || name == "const_deallocate" ||
                   name == "const_make_global");
    if (f.intrinsic == Intrinsic::None && !f.body) {
        f.body = unit.pool.make<Block>();
        f.body->refused = "this intrinsic";
    }
}

/* `const`, or #[rustc_comptime] */
void Parser::make_compile_time(Function &f, bool is_only, bool is_constant)
{
    f.is_compile_time = is_only;
    f.is_constant = is_constant || is_only;
    if (is_constant && is_only)
        refuse(f.at, nullptr,
               "a function cannot be both `comptime` and `const`");
}

/* extern "C" { fn f(...); static X: T; } */
void Parser::external_block()
{
    ExternalItems of{.convention = {.is_c = true}};
    if (at(TokenKind::OpenGroup)) {
        of.convention = calling_convention();
    } else if (at(TokenKind::String)) {
        const std::string_view name = unit.string_of(current);
        of.intrinsics =
            scope->in_core && (name == "intrinsic" || name == "rust-intrinsic");
        /* (by their names, X86Operation) */
        of.instructions = scope->in_core && name == "x86";
        if (of.intrinsics || of.instructions)
            advance();
        else
            of.convention = calling_convention();
    }
    expect(TokenKind::LeftBrace);
    Attributes own;
    inner_attributes(own);
    external_items(of);
    expect(TokenKind::RightBrace);
}

void Parser::external_items(const ExternalItems &of)
{
    while (!at(TokenKind::RightBrace) && !at(TokenKind::End)) {
        const Attributes given = attributes(Around::Foreign);
        refuse_test(given);
        if (given.is_left_out) {
            skip_item();
            continue;
        }
        if (Stream outside; given.macro.macro) {
            if (enter_attribute(given, given.macro, outside)) {
                external_items(of);
                leave(outside);
            }
            continue;
        }
        if (at_macro_call()) {
            ItemMacro call;
            if (enter_item_macro(call)) {
                external_items(of);
                leave_item_macro(call);
            }
            continue;
        }
        const Location starts = current.at;
        Visibility visible = visibility();
        if (at_delegation()) {
            unit.error(current.at, nullptr,
                       "delegation is not supported in `extern` blocks");
            advance();
            skip_item();
            continue;
        }
        /* (an extern type is only pointed to) */
        if (at(TokenKind::Type))
            gate(current.at, "extern_types", "extern types are experimental");
        if (take(TokenKind::Type)) {
            structure(visible, {}, false);
            unit.adts[unit.adts.size() - 1]->is_external = true;
            continue;
        }
        bool is_safe = at_word("safe");
        if (is_safe || at(TokenKind::Unsafe))
            advance();
        if (take(TokenKind::Static)) {
            auto *c = unit.pool.make<Constant>();
            c->is_static = c->is_external = true;
            c->is_safe = is_safe;
            c->is_weak = given.is_weak;
            c->placement = given.placement;
            c->visibility = visible;
            c->module = scope;
            c->is_mutable = take(TokenKind::Mut);
            c->at = current.at;
            c->name = identifier();
            c->link_name = given.symbol_of(c->name);
            if (!c->link_name)
                c->link_name = c->name;
            c->annotation = constant_type(c->is_static);
            expect(TokenKind::Semicolon);
            unit.constants.push_back(c);
            continue;
        }
        is_foreign = true;
        Function *f = function(true);
        is_foreign = false;
        f->is_unsafe = !is_safe;
        f->starts = starts;
        f->visibility = visible;
        if (f->body) {
            unit.error(f->at, nullptr,
                       "a function in an `extern` block has no body");
            /* (it is not looked at) */
            f->body = nullptr;
            bodies.pop_back();
        }
        if (f->has_self)
            misplaced_self(*f);
        if (of.instructions) {
            f->intrinsic = Intrinsic::Instruction;
        } else if (of.intrinsics) {
            make_intrinsic(*f);
        } else {
            if (f->is_variadic && !of.convention.is_c && !of.intrinsics)
                unit.error(f->at, "E0045",
                           "C-variadic functions with the \"Rust\" calling "
                           "convention are not supported");
            f->is_c = of.convention.is_c;
            f->is_tracked = given.is_tracked;
            f->is_unwinding = of.convention.is_unwinding;
            f->link_name = given.symbol_of(f->name);
            if (!f->link_name)
                f->link_name = f->name;
        }
        unit.functions.push_back(f);
    }
}

/* ---- structs, enums ---- */

void Parser::variant_fields(Variant &v)
{
    OwnedArray<FieldSyntax> fields;
    const Stream open = here();
    TokenKind end = TokenKind::RightBrace;
    if (take(TokenKind::LeftParenthesis)) {
        v.shape = Variant::Shape::Tuple;
        end = TokenKind::RightParenthesis;
    } else if (take(TokenKind::LeftBrace)) {
        v.shape = Variant::Shape::Named;
    } else {
        return;
    }
    while (!at(end) && !at(TokenKind::End)) {
        const bool is_left_out = attributes(Around::Field).is_left_out,
                   was_matching = matching;
        matching = matching || is_left_out;
        FieldSyntax f;
        /* (an enum's fields are as public as it) */
        if (v.adt->is_enum)
            refuse_visibility();
        const Visibility visible = visibility();
        if (!v.adt->is_enum)
            f.visibility = visible;
        f.at = current.at;
        if (v.shape == Variant::Shape::Named) {
            f.name = identifier();
            expect(TokenKind::Colon);
        } else {
            std::array<char, 16> number{};
            snprintf(number.data(), number.size(), "%u", fields.size());
            f.name = unit.intern(unit.pool.text(
                number.data(), strlen(number.data()), "", 0, ""));
        }
        for (const FieldSyntax &other : fields)
            if (f.name && !is_left_out && other.name == f.name)
                unit.error(f.at, "E0124", "field `%.*s` is already declared",
                           unit.length_of(f.name), unit.text_of(f.name));
        const uint32_t from = position;
        f.type = type_in("field types");
        f.written = {.items = tokens.items + from, .count = position - from};
        matching = was_matching;
        if (!is_left_out && !failed)
            fields.push_back(f);
        if (v.shape == Variant::Shape::Named && !take(TokenKind::Comma))
            break;
        if (v.shape == Variant::Shape::Tuple && !list_goes_on(end))
            break;
    }
    expect(end);
    if (v.shape == Variant::Shape::Named)
        v.is_unfinished = resume_behind(open);
    v.fields = unit.pool.list(fields);
}

/* after `struct` or `union` (reference.items.union) */
void Parser::structure(Visibility visible, const Attributes &given,
                       bool is_union)
{
    auto *a = unit.pool.make<Adt>();
    a->module = scope;
    a->visibility = visible;
    a->derives = given.derives & ~derive::written;
    a->derived = given.derived;
    a->is_union = is_union;
    a->representation = given.representation;
    a->is_never_null = given.is_never_null;
    a->is_fundamental = given.is_fundamental;
    a->must_use = given.must_use;
    a->must_not_suspend = given.must_not_suspend;
    a->has_minor_destructor = given.has_minor_destructor;
    a->at = current.at;
    if (a->representation.packed && a->representation.align > 1)
        unit.error(a->at, "E0587",
                   "type has conflicting packed and align representation "
                   "hints");
    a->name = identifier();
    const uint32_t from = position;
    a->generics = generics();
    HeaderText written{.generics = written_since(from)};
    const uint32_t conditions_from = position;
    where_clause(a->generics);
    written.conditions = written_since(conditions_from);
    Variant v{.name = a->name, .at = a->at};
    v.adt = a;
    v.is_open = given.is_open;
    bool braces = at(TokenKind::LeftBrace);
    has_nonzero = false;
    field_values = nullptr;
    variant_fields(v);
    a->is_never_null = a->is_never_null || has_nonzero;
    a->values = field_values;
    if (!braces) {
        const uint32_t later_from = position;
        where_clause(a->generics);
        if (position > later_from)
            written.conditions = written_since(later_from);
        expect(TokenKind::Semicolon);
    }
    a->variants = unit.pool.list(&v, 1);
    unit.adts.push_back(a);
    if (given.lang && !scope->root()->has_own_core)
        unit.lang_items.push_back({.name = given.lang, .adt = a});
    a->is_phantom = given.lang && unit.is_named(given.lang, "phantom_data");
    written_derives(*a, given.derives, written);
}

/* the tokens from the position `from` to the current one */
List<Token> Parser::written_since(uint32_t from) const
{
    return {.items = tokens.items + from, .count = position - from};
}

void Parser::enumeration(Visibility visible, const Attributes &given)
{
    auto *a = unit.pool.make<Adt>();
    a->module = scope;
    a->visibility = visible;
    a->derives = given.derives & ~derive::written;
    a->derived = given.derived;
    a->is_enum = true;
    a->must_use = given.must_use;
    a->must_not_suspend = given.must_not_suspend;
    a->has_minor_destructor = given.has_minor_destructor;
    a->is_open = given.is_open;
    a->representation = given.representation;
    a->at = current.at;
    a->representation.packed = 0;
    a->name = identifier();
    const uint32_t from = position;
    a->generics = generics();
    HeaderText written{.generics = written_since(from)};
    const uint32_t conditions_from = position;
    where_clause(a->generics);
    written.conditions = written_since(conditions_from);
    expect(TokenKind::LeftBrace);
    OwnedArray<Variant> variants;
    while (!at(TokenKind::RightBrace) && !at(TokenKind::End)) {
        const Attributes own = attributes(Around::Variant);
        refuse_visibility();
        visibility();
        Variant v;
        v.is_default = own.is_default;
        v.is_open = own.is_open;
        v.at = current.at;
        v.adt = a;
        v.index = variants.size();
        v.name = identifier();
        variant_fields(v);
        if (take(TokenKind::Equal))
            v.discriminant = expression_with_tokens(false);
        if (!own.is_left_out && !failed)
            variants.push_back(v);
        if (!list_goes_on(TokenKind::RightBrace))
            break;
    }
    expect(TokenKind::RightBrace);
    a->variants = unit.pool.list(variants);
    if (a->variants.empty() && !given.hints.empty())
        refuse(given.hints[0].at, "E0084",
               "unsupported representation for zero-variant enum");
    /* (a C enum with a number's size is one or the other) */
    bool has_fields = false;
    for (const Variant &v : a->variants)
        has_fields = has_fields || v.shape != Variant::Shape::Unit;
    if (!has_fields && a->representation.is_c && a->representation.number)
        refuse(given.hints[0].at, "E0566", "conflicting representation hints");
    unit.adts.push_back(a);
    if (given.lang && !scope->root()->has_own_core)
        unit.lang_items.push_back({.name = given.lang, .adt = a});
    written_derives(*a, given.derives, written);
}

/* ---- the others ---- */

void Parser::defined_by(const Attributes &given, Function *f, Constant *c)
{
    if (!given.defines.empty())
        unit.definers.push_back(
            {.function = f, .constant = c, .aliases = given.defines});
}

/* after const or static */
/* behind the name of a constant or a static.  One without a type is an error
   that nothing else follows from */
TypeSyntax *Parser::constant_type(bool is_static)
{
    const bool has_colon = take(TokenKind::Colon);
    if (!recovers() || (!at(TokenKind::Equal) && !at(TokenKind::Semicolon))) {
        if (!has_colon)
            expect(TokenKind::Colon);
        return type_in("the types of constants");
    }
    const Token &last = tokens[position - 1];
    const char *what = "const";
    if (is_static)
        what = "static";
    unit.error({.at = last.at.at + last.length, .expansion = last.at.expansion},
               nullptr, "missing type for `%s` item", what);
    auto *made = unit.pool.make<TypeSyntax>();
    made->at = last.at;
    made->is_wrong = true;
    return made;
}

void Parser::constant(Visibility visible, const Attributes &given)
{
    auto *c = unit.pool.make<Constant>();
    c->is_static = tokens[position - 1].kind == TokenKind::Static;
    c->is_mutable = c->is_static && take(TokenKind::Mut);
    c->visibility = visible;
    c->module = scope;
    c->at = current.at;
    c->name = identifier();
    c->link_name = given.symbol_of(c->name);
    c->placement = given.placement;
    if (given.is_allocator)
        unit.allocator = c;
    Generics own;
    if (!c->is_static) {
        gate_generic_constant();
        own = generics();
    }
    c->annotation = constant_type(c->is_static);
    where_clause(own);
    if (c->is_static)
        c->implementable = implementable(given, nullptr, c);
    if (c->implementable && take(TokenKind::Semicolon)) {
        c->is_external = true;
        unit.constants.push_back(c);
        return;
    }
    expect(TokenKind::Equal);
    const Location starts = current.at;
    value_of(c);
    if (!c->is_static) {
        gate_generic_constant();
        where_clause(own);
    }
    expect(TokenKind::Semicolon);
    /* (generic_const_items: as an associated one, a function's) */
    if (own.count || !own.lifetimes.empty()) {
        auto *f = unit.pool.make<Function>();
        f->generics = own;
        f->visibility = visible;
        f->at = c->at;
        f->name = c->name;
        give_value(f, c, starts, true);
    }
    unit.constants.push_back(c);
    defined_by(given, nullptr, c);
}

/* after `type`; declared_only: a trait's, which its impls define */
Alias *Parser::alias(bool declared_only, Visibility visible)
{
    auto *a = unit.pool.make<Alias>();
    a->module = scope;
    a->visibility = visible;
    a->at = current.at;
    a->name = identifier();
    a->generics = generics();
    if (declared_only) {
        /* (type A: B<C: D> says it of <Self::A as B>::C) */
        PathSegment self{.name = unit.intern("Self"), .at = a->at};
        const std::array<PathSegment, 2> own{
            self, PathSegment{.name = a->name, .at = a->at}};
        TypeSyntax *subject = named_type(self.name, a->at);
        subject->path->segments = unit.pool.list(own.data(), 2);
        OwnedArray<Predicate> of_generic;
        OwnedArray<Predicate> *implied = &of_generic;
        if (a->generics.empty() && of_types)
            implied = of_types;
        a->may_be_unsized = scope->root()->has_no_implicit_bounds;
        if (take(TokenKind::Colon)) {
            bounds_of(subject, a->bounds, a->may_be_unsized, *implied);
            a->outlives = bound_lifetimes;
        }
        /* (associated_type_defaults: an impl's that does not say) */
        where_clause(a->generics);
        if (at(TokenKind::Equal))
            gate(a->at, "associated_type_defaults",
                 "associated type defaults are unstable");
        if (take(TokenKind::Equal))
            a->type = type_in(nullptr);
    } else {
        /* (before the type it is out of date, but allowed) */
        where_clause(a->generics);
        expect(TokenKind::Equal);
        /* (type_alias_impl_trait: each `impl A` is a type of the alias's) */
        auto *made = unit.pool.make<Function>();
        *made = {.is_alias = true,
                 .name = a->name,
                 .at = a->at,
                 .generics = a->generics};
        made->module = scope;
        OwnedArray<TypeSyntax *> found;
        OwnedArray<TypeSyntax *> *outer_opaques = opaques;
        Function *outer_impl = impl_of;
        opaques = &found;
        impl_of = made;
        made->result = a->type = type_in(nullptr);
        opaques = outer_opaques;
        impl_of = outer_impl;
        for (const TypeSyntax *t : found)
            if (is_of_impl)
                gate(t->at, "impl_trait_in_assoc_type",
                     "`impl Trait` in associated types is unstable");
            else
                gate(t->at, "type_alias_impl_trait",
                     "`impl Trait` in type aliases is unstable");
        if (!found.empty()) {
            unit.has_opaque_items = unit.has_opaque_items || scope->is_block;
            made->opaques = unit.pool.list(found);
            a->opaque = made;
        }
    }
    return a;
}

/* a trait's or an impl's: `type I<'a> where Self: 'a;`.  Lifetimes are not
   looked at, so I<'a> is one type for all of them */
Alias *Parser::associated_alias(bool declared_only)
{
    is_of_impl = !declared_only;
    Alias *a = alias(declared_only, {});
    is_of_impl = false;
    where_clause(a->generics);
    expect(TokenKind::Semicolon);
    return a;
}

/* reference.items.use: what follows `prefix` */
Path *Parser::path_so_far(const OwnedArray<PathSegment> &prefix, Location where)
{
    auto *p = unit.pool.make<Path>();
    p->at = where;
    p->scope = scope;
    p->segments = unit.pool.list(prefix);
    if (!prefix.empty())
        unit.note_crate(scope, prefix[0].name);
    return p;
}

void Parser::use_tree(Visibility visible, bool is_global,
                      OwnedArray<PathSegment> &prefix)
{
    depth++;
    if (is_too_deep()) {
        unsupported("a `use` nested this deep");
        depth--;
        return;
    }
    size_t outside = prefix.size();
    Import made;
    made.at = current.at;
    UseTree tree{.at = current.at, .word = use_at, .statement = unit.uses};
    if (prefix.empty() && position && !is_nested_use &&
        tokens[position - 1].kind == TokenKind::PathSeparator)
        tree.at = tokens[position - 1].at;
    bool is_done = false;
    /* {::a, ::b} */
    if (prefix.empty() && take(TokenKind::PathSeparator))
        is_global = true;
    while (!is_done) {
        if (take(TokenKind::LeftBrace)) {
            if (at(TokenKind::RightBrace) && !scope->in_core) {
                if (!prefix.empty())
                    tree.path = path_so_far(prefix, made.at);
                tree.end = current.at;
                tree.end.at += current.length;
                unit.use_trees.push_back(tree);
            }
            is_nested_use = true;
            while (!at(TokenKind::RightBrace) && !at(TokenKind::End)) {
                use_tree(visible, is_global, prefix);
                if (!take(TokenKind::Comma))
                    break;
            }
            expect(TokenKind::RightBrace);
            prefix.resize(outside);
            depth--;
            return;
        }
        made.all = take(TokenKind::Star);
        /* (in 2015 a path is from the crate's root on) */
        if (made.all && prefix.empty() &&
            unit.edition_at(made.at, *scope) < 2018) {
            tree.path = path_so_far(prefix, made.at);
            prefix.push_back({.name = unit.intern("crate"), .at = made.at});
            is_global = false;
        }
        /* m::{self}: m */
        made.type_only = !prefix.empty() && take(TokenKind::SelfValue);
        if (!made.all && !made.type_only) {
            bool is_group = take(TokenKind::OpenGroup);
            if (at(TokenKind::DollarCrate)) {
                if (!prefix.empty())
                    fail("a path within one crate");
                else
                    use_crate = crate_of(unit, current.at);
            }
            prefix.push_back(segment(true));
            while (is_group && take(TokenKind::PathSeparator))
                prefix.push_back(segment(true));
            if (is_group)
                expect(TokenKind::CloseGroup);
        }
        is_done = made.all || made.type_only || !take(TokenKind::PathSeparator);
    }
    if (prefix.empty()) {
        fail("a path");
        depth--;
        return;
    }
    made.name = prefix[prefix.size() - 1].name;
    made.name_at = prefix[prefix.size() - 1].at;
    if (!made.all && !at(TokenKind::As) &&
        (unit.is_named(made.name, "self") ||
         unit.is_named(made.name, "super") ||
         unit.is_named(made.name, "crate") ||
         unit.is_named(made.name, "$crate"))) {
        refuse(made.at, nullptr, "imports need to be explicitly named");
        prefix.resize(outside);
        depth--;
        return;
    }
    if (!made.all && take(TokenKind::As)) {
        made.name = {};
        made.name_at = current.at;
        if (at_word("_"))
            advance();
        else
            made.name = identifier();
    }
    made.path = unit.pool.make<Path>();
    made.path->at = made.at;
    made.path->scope = made.in = scope;
    made.inside = nested;
    made.path->is_global = is_global;
    made.path->macro_crate = use_crate;
    made.path->segments = unit.pool.list(prefix);
    unit.note_crate(scope, prefix[0].name);
    made.visibility = visible;
    auto *kept = unit.pool.make<Import>();
    *kept = made;
    unit.add(kept);
    if (!scope->in_core && !matching && position) {
        const Token &last = tokens[position - 1];
        tree.end = last.at;
        tree.end.at += last.length;
        tree.import = kept;
        unit.use_trees.push_back(tree);
    }
    /* `pub(crate) use m;`: a macro in scope here gets a path to it */
    if (prefix.size() == 1 && !made.all && !is_global)
        if (const MacroRules *m = find_macro(unit, *made.path, textual))
            unit.define(scope, made.name)->macro = m;
    /* reference.items.use.path.edition2018: until then from the crate's root */
    const Name first = prefix[0].name;
    if (unit.edition_at(prefix[0].at, *scope) == 2015 && !use_crate &&
        !unit.is_named(first, "crate") && !unit.is_named(first, "self") &&
        !unit.is_named(first, "super"))
        made.path->is_global = true;
    prefix.resize(outside);
    depth--;
}

void Parser::use_declaration(Visibility visible)
{
    OwnedArray<PathSegment> prefix;
    bool is_global = take(TokenKind::PathSeparator);
    use_crate = nullptr;
    is_nested_use = false;
    unit.uses++;
    use_at = {};
    if (position)
        use_at = tokens[position - 1].at;
    if (is_global && position > 1)
        use_at = tokens[position - 2].at;
    use_tree(visible, is_global, prefix);
    expect(TokenKind::Semicolon);
}

/* `extern crate name as other;` at a crate's root, other in all of it.  by: it, or
   null when it is only looked at */
void Parser::name_crate(Name name, Name other, Import *by)
{
    const Definitions *crate = unit.extern_named(scope, name);
    Module *known = nullptr;
    if (crate)
        known = crate->submodule;
    else if (unit.is_named(name, "self"))
        known = scope->root();
    if (!known)
        return;
    if (!scope->crates)
        scope->crates = unit.pool.make<Module>();
    Definitions *made = unit.define(scope->crates, other);
    made->submodule = known;
    made->binding(Namespace::Type).by = by;
}

/* extern crate core as c; */
void Parser::external_crate(Visibility visible, const Attributes &given)
{
    advance(); /* `crate` */
    auto *i = unit.pool.make<Import>();
    PathSegment named{.name = current.name, .at = current.at};
    i->at = current.at;
    if (take(TokenKind::SelfValue))
        named.name = unit.intern("self");
    else
        i->name = identifier();
    bool is_on_demand = false;
    if (!scope->in_core && !unit.extern_named(scope, named.name))
        if (Module *known = crate_on_demand(unit, named.name)) {
            unit.define(unit.externs, named.name)->submodule = known;
            is_on_demand = true;
        }
    unit.note_crate(scope, named.name);
    if (take(TokenKind::As)) {
        i->name = {};
        if (at_word("_"))
            advance();
        else
            i->name = identifier();
    }
    i->path = unit.pool.make<Path>();
    i->path->at = named.at;
    i->path->scope = i->in = scope;
    i->inside = nested;
    i->path->is_global = i->path->is_crate = true;
    i->path->segments = unit.pool.list(&named, 1);
    i->visibility = visible;
    i->type_only = true;
    unit.add(i);
    expect(TokenKind::Semicolon);
    if (!scope->parent && i->name)
        name_crate(named.name, i->name, i);
    if (!scope->in_core)
        unit.extern_crates.push_back(
            {.import = i, .has_macros = given.keeps_macros});
    /* (a name that is in all of the crate only by this) */
    if (!scope->in_core && !scope->parent && scope->crates &&
        (is_on_demand || i->name != named.name))
        if (Definitions *d = unit.definitions(scope->crates, i->name))
            d->type.by = i;
    if (given.keeps_macros)
        macro_crate(given, named.name, named.at);
}

/* #[macro_use] extern crate name; */
void Parser::macro_crate(const Attributes &given, Name name, Location where)
{
    const Definitions *crate = unit.extern_named(scope, name);
    if (!crate || !crate->submodule || crate->submodule->in_core)
        return;
    if (scope->parent) {
        unit.error(where, "E0468",
                   "an `extern crate` loading macros into the current crate "
                   "must be at the crate root");
        return;
    }
    /* (find_macro_crates was here) */
    for (const MacroCrate *c = scope->macro_crates; c; c = c->before)
        if (c->at.at == where.at && c->at.expansion == where.expansion)
            return;
    for (const Name wanted : given.macros)
        if (!exported_macro(unit, crate->submodule, wanted))
            unit.error(where, "E0469", "imported macro not found: `%.*s`",
                       unit.length_of(wanted), unit.text_of(wanted));
    auto *made = unit.pool.make<MacroCrate>();
    made->at = where;
    made->crate = crate->submodule;
    made->has_names = given.names_macros;
    made->names = given.macros;
    made->before = scope->macro_crates;
    scope->macro_crates = made;
}

/* the extern crates of a crate's root file: what is before them knows the
   macros of those with #[macro_use], and all by their names */
void Parser::find_macro_crates()
{
    const uint32_t start = position;
    uint32_t first = 0; /* the first of an item's attributes */
    bool has_attributes = false;
    while (!at(TokenKind::End) && !failed) {
        if (at(TokenKind::Hash)) {
            if (!has_attributes)
                first = position;
            has_attributes = true;
            advance();
            if (take(TokenKind::Not))
                has_attributes = false;
            skip_tree();
            continue;
        }
        if (at(TokenKind::Pub) ||
            (has_attributes && at(TokenKind::LeftParenthesis))) {
            skip_tree();
            continue;
        }
        if (at(TokenKind::Extern) && ahead(1).kind == TokenKind::Crate) {
            Attributes given;
            if (has_attributes) {
                go_to(first);
                given = attributes();
            }
            visibility();
            advance();
            advance();
            const Location where = current.at;
            Name name;
            if (take(TokenKind::SelfValue))
                name = unit.intern("self");
            else
                name = identifier();
            if (!given.is_left_out && take(TokenKind::As) && !at_word("_") &&
                at(TokenKind::Identifier))
                name_crate(name, current.name, nullptr);
            if (!given.is_left_out && given.keeps_macros)
                macro_crate(given, name, where);
        }
        has_attributes = false;
        if (!at(TokenKind::End))
            skip_tree();
    }
    if (!failed)
        go_to(start);
}

/* ---- modules ---- */

/* the directory a path's last name is in, ended by its separator */
const char *directory_of(Unit &unit, const char *path)
{
    return unit.pool.text(path, Unit::directory_length(path), "", 0, "");
}

static bool is_of_arch(const Unit &unit, const Module &m)
{
    return m.in_core && m.parent && m.parent->parent &&
           unit.is_named(m.parent->parent->name, "core_arch");
}

/* core::arch's functions that need more than AVX-512F are 73000 lines, which are
   not read: the module is there, and empty */
static bool is_of_wide_vectors(const Unit &unit, const Module &m)
{
    if (!is_of_arch(unit, m))
        return false;
    const std::string_view name{unit.text_of(m.name),
                                static_cast<size_t>(unit.length_of(m.name))};
    constexpr auto others = std::to_array<std::string_view>(
        {"amx", "avxneconvert", "gfni", "kl", "movrs", "vaes", "vpclmulqdq"});
    bool found = name.starts_with("avx512") && name != "avx512f";
    for (const std::string_view other : others)
        found = found || name == other;
    return found;
}

/* reference.items.mod.outlined: m.rs or m/mod.rs, or where #[path] says */
void Parser::file_module(Module *m, const Attributes &given)
{
    if (is_of_wide_vectors(unit, *m)) {
        unit.add(m);
        return;
    }
    const char *name = unit.text_of(m->name);
    auto length = static_cast<size_t>(unit.length_of(m->name));
    std::string_view replaced;
    if (is_of_arch(unit, *m))
        replaced = arch_module({name, length});
    if (!replaced.empty()) {
        const uint32_t own_text = unit.add_source(
            unit.pool.text(inside, strlen(inside), name, length, ".rs"),
            replaced.data(), replaced.size());
        unit.sources[own_text].crate = scope->root();
        Parser file(unit, bodies, own_text, m, this);
        file.textual = textual;
        file.nested = nested;
        file.beside = beside;
        file.inside = inside;
        file.file();
        return;
    }
    size_t beside_length = strlen(beside), inside_length = strlen(inside);
    const char *path = nullptr;
    const char *own = unit.pool.text(inside, inside_length, name, length, "/");
    uint32_t loaded = 0;
    bool found = false;
    if (!given.path.empty()) {
        const char *said = static_cast<const char *>(
            static_cast<const void *>(given.path.items));
        if (Unit::is_absolute({said, given.path.count}))
            path = unit.pool.text(said, given.path.count, "", 0, "");
        else if (inline_modules)
            path = unit.pool.text(inside, inside_length, said, given.path.count,
                                  "");
        else
            path = unit.pool.text(beside, beside_length, said, given.path.count,
                                  "");
        found = unit.load(path, loaded);
        own = directory_of(unit, path);
    } else {
        path = unit.pool.text(inside, inside_length, name, length, ".rs");
        const char *other =
            unit.pool.text(inside, inside_length, name, length, "/mod.rs");
        found = unit.load(path, loaded);
        uint32_t second = 0;
        if (unit.load(other, second)) {
            if (found)
                unit.error(m->at, "E0761",
                           "file for module `%.*s` found at both \"%s\" and "
                           "\"%s\"",
                           unit.length_of(m->name), name, path, other);
            found = true;
            loaded = second;
            path = other;
        }
    }
    if (!found || given.has_bad_path)
        unit.add(m);
    if (given.has_bad_path)
        return;
    if (!found) {
        unit.error(m->at, "E0583", "file not found for module `%.*s`: %s",
                   unit.length_of(m->name), name, path);
        return;
    }
    uint32_t files = 0;
    constexpr uint32_t most_files = 100;
    for (const Parser *p = this; p; p = p->outer)
        if (++files > most_files ||
            !strcmp(unit.sources[p->source].path, path) ||
            (unit.sources[loaded].file &&
             unit.sources[p->source].file == unit.sources[loaded].file &&
             unit.sources[p->source].device == unit.sources[loaded].device)) {
            unit.add(m);
            unit.error(m->at, nullptr, "circular modules: %s", path);
            return;
        }
    unit.sources[loaded].crate = scope->root();
    Parser file(unit, bodies, loaded, m, this);
    file.textual = textual;
    file.nested = nested;
    file.beside = directory_of(unit, path);
    file.inside = own;
    file.file();
    if (given.keeps_macros || file.keeps_macros)
        textual = file.textual;
}

void Parser::module(Visibility visible, const Attributes &given)
{
    auto *m = unit.pool.make<Module>();
    m->at = current.at;
    m->name = identifier();
    m->parent = scope;
    m->inside = nested;
    m->visibility = visible;
    m->in_core = scope->in_core;
    m->edition = scope->edition;
    if (take(TokenKind::Semicolon)) {
        if (scope->is_block && given.path.empty()) {
            unit.error(m->at, nullptr,
                       "cannot declare a file module inside a block unless it "
                       "has a path attribute");
            unit.add(m);
            return;
        }
        file_module(m, given);
        return;
    }
    depth++;
    if (is_too_deep()) {
        unsupported("a module nested this deep");
        depth--;
        return;
    }
    expect(TokenKind::LeftBrace);
    const char *around = inside;
    scope = m;
    const MacroRules *outside = textual;
    Attributes own;
    inner_attributes(own, Around::InnerModule);
    List<uint8_t> path = given.path;
    if (path.empty())
        path = own.path;
    if (path.empty()) {
        inside =
            unit.pool.text(inside, strlen(inside), unit.text_of(m->name),
                           static_cast<size_t>(unit.length_of(m->name)), "/");
    } else {
        const char *said =
            static_cast<const char *>(static_cast<const void *>(path.items));
        const char *from = inside;
        if (!inline_modules)
            from = beside;
        if (Unit::is_absolute({said, path.count}))
            from = "";
        inside = unit.pool.text(from, strlen(from), said, path.count, "/");
    }
    inline_modules++;
    allows_overflow = allows_overflow || own.allows_overflow;
    m->no_prelude = given.no_prelude || own.no_prelude;
    if (!own.is_left_out)
        unit.add(m);
    while (own.is_left_out && !at(TokenKind::RightBrace) && !at(TokenKind::End))
        skip_tree();
    while (!at(TokenKind::RightBrace) && !at(TokenKind::End))
        attributed_item();
    expect(TokenKind::RightBrace);
    scope = m->parent;
    if (!given.keeps_macros && !own.keeps_macros)
        textual = outside;
    inline_modules--;
    inside = around;
    depth--;
}

/* ---- traits, impls ---- */

/* f is the function of c's value */
void Parser::give_value(Function *f, Constant *c, Location starts,
                        bool has_value)
{
    f->module = c->module;
    f->result = c->annotation;
    f->constant = c;
    c->function = f;
    if (!has_value)
        return;
    /* (c's may be read later) */
    f->body = unit.pool.make<Block>();
    f->body->at = starts;
    f->body->scope = c->module;
    f->body->tail = c->value;
}

/* const N: T = value;, after `const`, for the impl or trait that f has: f is
   the function of its value */
Constant *Parser::associated_constant(Function *f)
{
    auto *c = unit.pool.make<Constant>();
    c->module = f->module = scope;
    c->visibility = f->visibility;
    c->at = f->at = current.at;
    c->name = f->name = identifier();
    gate_generic_constant();
    f->generics = generics();
    c->annotation = constant_type(c->is_static);
    where_clause(f->generics);
    const bool has_value = take(TokenKind::Equal);
    const Location starts = current.at;
    if (has_value)
        value_of(c);
    give_value(f, c, starts, has_value);
    if (!has_value && f->impl) {
        unit.error(c->at, nullptr,
                   "associated constant in `impl` without body");
    }
    gate_generic_constant();
    where_clause(f->generics);
    expect(TokenKind::Semicolon);
    return c;
}

/* whether t is Self::A, or <Self::A as B>::C */
static bool is_of_self(const Unit &unit, const TypeSyntax &t)
{
    const TypeSyntax *at = &t;
    while (at->kind == TypeSyntax::Kind::Path && at->path->of)
        at = at->path->of;
    /* Self::A, <Self as B>::A */
    return at->kind == TypeSyntax::Kind::Path &&
           (at != &t || at->path->segments.count > 1) &&
           unit.is_named(at->path->segments[0].name, "Self");
}

void Parser::trait(Visibility visible, const Attributes &given)
{
    auto *t = unit.pool.make<Trait>();
    const uint32_t begins = position;
    t->at = current.at;
    t->module = scope;
    t->visibility = visible;
    t->name = identifier();
    t->must_use = given.must_use;
    t->must_not_suspend = given.must_not_suspend;
    t->is_constant = allows_conditional = are_constant;
    t->generics = generics();
    bool unused = false;
    if (take(TokenKind::Colon)) {
        OwnedArray<Predicate> predicates;
        for (const Predicate &p : t->generics.predicates)
            predicates.push_back(p);
        bounds_of(named_type(unit.intern("Self"), t->at), t->supertraits,
                  unused, predicates);
        t->outlives = bound_lifetimes;
        for (uint32_t i = t->generics.predicates.count; i < predicates.size();
             i++)
            predicates[i].is_implied = true;
        t->generics.predicates = unit.pool.list(predicates);
    }
    const bool is_alias = take(TokenKind::Equal);
    if (is_alias && !at(TokenKind::Where) && !at(TokenKind::Semicolon)) {
        OwnedArray<Predicate> predicates;
        for (const Predicate &p : t->generics.predicates)
            predicates.push_back(p);
        bounds_of(named_type(unit.intern("Self"), t->at), t->supertraits,
                  unused, predicates);
        t->generics.predicates = unit.pool.list(predicates);
    }
    where_clause(t->generics);
    /* (where Self: A is trait B: A) */
    OwnedArray<Path *> supertraits;
    for (Path *super : t->supertraits)
        supertraits.push_back(super);
    OwnedArray<Lifetime> outlives;
    for (const Lifetime &one : t->outlives)
        outlives.push_back(one);
    OwnedArray<Predicate> others;
    for (const Predicate &p : t->generics.predicates) {
        const Path *path = p.type->path;
        if (p.type->kind != TypeSyntax::Kind::Path || path->of ||
            path->segments.count != 1 ||
            !unit.is_named(path->segments[0].name, "Self")) {
            others.push_back(p);
            /* (an alias stands for its bounds, whatever they are on) */
            if (is_alias)
                others[others.size() - 1].is_implied = true;
            continue;
        }
        for (Path *super : p.bounds)
            supertraits.push_back(super);
        for (const Lifetime &one : p.outlives) {
            /* (for<'a> Self: 'a) */
            Lifetime lasting = one;
            for (const LifetimeParameter &any : p.binder)
                if (any.name == one.name)
                    lasting.name = unit.intern("static");
            outlives.push_back(lasting);
        }
    }
    t->outlives = unit.pool.list(outlives);
    t->supertraits = unit.pool.list(supertraits);
    t->generics.predicates = unit.pool.list(others);
    if (is_alias) {
        gate(t->at, "trait_alias", "trait aliases are experimental");
        t->is_alias = true;
        expect(TokenKind::Semicolon);
        unit.traits.push_back(t);
        alias_impl(*t);
        return;
    }
    const Stream open = here();
    expect(TokenKind::LeftBrace);
    const bool is_open = !failed;
    Attributes inner;
    inner_attributes(inner);
    /* (they are of its name, too) */
    if (!inner.levels.empty())
        keep_levels(inner, begins, position);
    Members members;
    OwnedArray<Predicate> implied;
    for (const Predicate &p : t->generics.predicates) {
        implied.push_back(p);
        /* (where Self::A: B is type A: B) */
        if (is_of_self(unit, *p.type))
            implied.back().is_implied = true;
    }
    const uint32_t written = implied.size();
    OwnedArray<Predicate> *outer_implied = of_types;
    of_types = &implied;
    generics_around = &t->generics;
    trait_members(t, members);
    generics_around = nullptr;
    of_types = outer_implied;
    for (uint32_t i = written; i < implied.size(); i++)
        implied[i].is_implied = true;
    t->generics.predicates = unit.pool.list(implied);
    expect(TokenKind::RightBrace);
    if (is_open)
        resume_behind(open);
    t->functions = unit.pool.list(members.functions);
    t->types = unit.pool.list(members.types);
    t->constants = unit.pool.list(members.constants);
    t->may_overlap = given.may_overlap;
    t->is_built_in = given.is_built_in;
    t->is_fundamental = given.is_fundamental;
    unit.traits.push_back(t);
    if (given.lang && scope->root()->has_own_core)
        t->stands_for = unit.lang_trait(given.lang);
    else if (given.lang)
        unit.lang_items.push_back({.name = given.lang, .trait = t});
}

/* `auto trait` */
void Parser::check_auto_trait(const Trait &t)
{
    if (!t.generics.empty() || !t.generics.lifetimes.empty())
        refuse(t.at, "E0567", "auto traits cannot have generic parameters");
    if (!t.supertraits.empty() || !t.outlives.empty())
        refuse(t.at, "E0568",
               "auto traits cannot have super traits or lifetime bounds");
    Location first{.at = UINT32_MAX};
    for (const Function *f : t.functions)
        if (f->at.at < first.at)
            first = f->at;
    for (const Alias *a : t.types)
        if (a->at.at < first.at)
            first = a->at;
    for (const Constant *c : t.constants)
        if (c->at.at < first.at)
            first = c->at;
    if (first.at != UINT32_MAX)
        refuse(first, "E0380", "auto traits cannot have associated items");
}

/* `trait A = B + C;`: every type that has B and C has A.
   impl<T, Self#: ?Sized + B<T> + C> A<T> for Self# {} */
void Parser::alias_impl(const Trait &t)
{
    const Name name = unit.intern("Self#");
    auto *i = unit.pool.make<Impl>();
    i->at = t.at;
    i->module = scope;
    i->is_constant = t.is_constant;
    Generic all{.name = name, .at = t.at, .bounds = t.supertraits};
    all.may_be_unsized = true;
    OwnedArray<Generic> generics;
    OwnedArray<TypeSyntax *> arguments;
    for (const Generic &g : t.generics) {
        generics.push_back(g);
        arguments.push_back(named_type(g.name, t.at));
    }
    generics.push_back(all);
    i->generics.predicates = t.generics.predicates;
    i->generics.lifetimes = t.generics.lifetimes;
    i->generics.orders = t.generics.orders;
    static_cast<List<Generic> &>(i->generics) = unit.pool.list(generics);
    i->self_type = named_type(name, t.at);
    i->trait_path = named_type(t.name, t.at)->path;
    i->trait_path->segments[0].has_arguments = !arguments.empty();
    i->trait_path->segments[0].arguments = unit.pool.list(arguments);
    OwnedArray<Lifetime> own;
    for (const LifetimeParameter &p : t.generics.lifetimes)
        own.push_back({.name = p.name, .at = p.at});
    i->trait_path->segments[0].lifetimes = unit.pool.list(own);
    unit.impls.push_back(i);
}

void Parser::trait_members(Trait *t, Members &out)
{
    while (!at(TokenKind::RightBrace) && !at(TokenKind::End)) {
        const Attributes given = attributes(Around::Trait);
        refuse_test(given);
        if (given.is_left_out) {
            skip_item();
            continue;
        }
        if (Stream outside; given.macro.macro) {
            if (enter_attribute(given, given.macro, outside)) {
                trait_members(t, out);
                leave(outside);
            }
            continue;
        }
        const ItemStart start = begin_item();
        const Location starts = current.at;
        if (at_macro_call()) {
            ItemMacro call;
            if (enter_item_macro(call)) {
                trait_members(t, out);
                leave_item_macro(call);
            }
            end_item(start);
            continue;
        }
        refuse_visibility();
        visibility();
        if (at_delegation()) {
            delegations({.at = current.at, .trait = t}, out.functions);
            continue;
        }
        if (take(TokenKind::Type)) {
            Alias *a = associated_alias(true);
            if (!end_item(start))
                out.types.push_back(a);
            continue;
        }
        if (at(TokenKind::Const) && ahead(1).kind == TokenKind::Identifier) {
            advance();
            auto *f = unit.pool.make<Function>();
            f->trait = t;
            allows_conditional = false;
            Constant *c = associated_constant(f);
            allows_conditional = are_constant;
            c->is_of_type = given.is_of_type;
            if (!end_item(start))
                out.constants.push_back(c);
            continue;
        }
        Function qualified;
        const bool is_final = at_word("final");
        if (is_final) {
            gate(current.at, "final_associated_functions",
                 "`final` on trait functions is experimental");
            advance();
        }
        if (at(TokenKind::Const))
            refuse(current.at, "E0379",
                   "functions in traits cannot be declared const");
        function_qualifiers(&qualified);
        refuse_async("async functions are not allowed in `const` traits");
        is_of_trait = true;
        allows_conditional = qualified.is_constant || are_constant;
        Function *f = function(true);
        const bool has_header = !failed;
        allows_conditional = are_constant;
        is_of_trait = false;
        f->is_final = is_final;
        f->is_unsafe = qualified.is_unsafe;
        check_unsafe_code(given, *f, starts, true);
        f->is_constant = are_constant;
        f->is_c = qualified.is_c;
        f->features = given.features;
        track(*f, given);
        f->never_panics = given.never_panics;
        f->is_naked = given.is_naked;
        refuse_naked(*f, given);
        f->must_use = given.must_use;
        f->is_unchecked = given.is_unchecked;
        f->placement = given.placement;
        f->was_safe = given.was_safe;
        f->inherits_overflow = given.inherits_overflow;
        f->is_inline = given.is_inline;
        if (given.is_main)
            unit.main = f;
        f->is_internal = given.is_internal;
        f->starts = starts;
        f->trait = t;
        /* (an impl may say more) */
        if (!f->opaques.empty() && !scope->in_core)
            unit.has_opaque_items = true;
        if (given.lang && (unit.is_named(given.lang, "fn_ptr_as_ptr") ||
                           unit.is_named(given.lang, "fn_ptr_from_ptr")))
            f->intrinsic = Intrinsic::SameBytes;
        defined_by(given, f, nullptr);
        if (!end_item(start) && has_header)
            out.functions.push_back(f);
    }
}

/* `impl <`: not of `impl <A as B>::C {}` */
bool Parser::starts_generics()
{
    const TokenKind first = ahead(1).kind, next = ahead(2).kind;
    if (first == TokenKind::Identifier)
        return next == TokenKind::Greater || next == TokenKind::Comma ||
               next == TokenKind::Colon || next == TokenKind::Equal ||
               next == TokenKind::GreaterEqual;
    return first == TokenKind::Greater || first == TokenKind::Hash ||
           first == TokenKind::Lifetime || first == TokenKind::Const;
}

void Parser::implementation(const Attributes &given, bool is_partial,
                            bool is_reserved)
{
    auto *i = unit.pool.make<Impl>();
    i->is_default = i->is_partial = is_partial;
    i->is_reserved = is_reserved;
    i->at = current.at;
    i->module = scope;
    const uint32_t first = conditional.size();
    if (!at(TokenKind::Less) || starts_generics())
        i->generics = generics();
    if (at(TokenKind::Not) && ahead(1).kind != TokenKind::LeftBrace &&
        ahead(1).kind != TokenKind::For) {
        gate(current.at, "negative_impls", "negative impls are experimental");
        i->is_negative = take(TokenKind::Not);
    }
    are_constant = are_constant || at(TokenKind::Const);
    if (are_constant)
        gate(current.at, "const_trait_impl",
             "const trait impls are experimental");
    if (take(TokenKind::Const))
        are_constant = true;
    i->is_constant = allows_conditional = are_constant;
    i->is_compile_time = given.is_compile_time;
    if (are_constant)
        conditional.resize(first);
    i->self_type = type_in("impl headers");
    bool is_any = false;
    if (take(TokenKind::For)) {
        if (i->self_type->kind != TypeSyntax::Kind::Path)
            unit.error(i->at, nullptr, "expected a trait, found type");
        else
            i->trait_path = i->self_type->path;
        if (i->trait_path)
            refuse_bindings(i->trait_path->last());
        is_any = scope->in_core && at_word("pattern_type");
        i->self_type = type_in("impl headers");
    }
    /* (of `pattern_type!(T is !null)`, which is T here: not of every T) */
    bool is_left_out = false;
    for (const Generic &g : i->generics)
        is_left_out = is_left_out ||
                      (is_any && i->self_type->kind == TypeSyntax::Kind::Path &&
                       i->self_type->path->segments[0].name == g.name);
    where_clause(i->generics);
    if (reuses_impl.at) {
        if (!i->trait_path) {
            unit.error(reuses_impl, nullptr, "only trait impls can be reused");
        } else if (i->is_negative) {
            unit.error(i->at, "E0749", "negative impls cannot have any items");
        }
        const Delegates all{.at = std::exchange(reuses_impl, {}), .impl = i};
        if (i->trait_path)
            delegate_all(all, *i->trait_path);
        else if (at(TokenKind::LeftBrace))
            skip_tree();
        else
            expect(TokenKind::Semicolon);
        if (i->is_negative)
            unit.refusals.push_back(i);
        else
            unit.impls.push_back(i);
        return;
    }
    const Stream open = here();
    expect(TokenKind::LeftBrace);
    const bool is_open = !failed;
    Attributes own;
    inner_attributes(own);
    is_left_out = is_left_out || own.is_left_out;
    while (own.is_left_out && !at(TokenKind::RightBrace) && !at(TokenKind::End))
        skip_tree();
    Members members;
    generics_around = &i->generics;
    implementation_members(i, members);
    generics_around = nullptr;
    expect(TokenKind::RightBrace);
    if (is_open)
        resume_behind(open);
    i->functions = unit.pool.list(members.functions);
    i->types = unit.pool.list(members.types);
    i->constants = unit.pool.list(members.constants);
    if (!is_left_out && (i->is_negative || i->is_reserved))
        unit.refusals.push_back(i);
    else if (!is_left_out)
        unit.impls.push_back(i);
    if (!is_left_out && !i->trait_path && !i->types.empty())
        unit.typed_impls.push_back(i);
}

/* an impl's items have names of their own in it */
template <class T>
static void require_new(Unit &unit, const Impl &i,
                        const OwnedArray<T *> &others, const T &made)
{
    const char *code = "E0592";
    if (i.trait_path)
        code = "E0201";
    for (const T *other : others)
        if (other->name == made.name)
            unit.error(made.at, code, "duplicate definitions with name `%.*s`",
                       unit.length_of(made.name), unit.text_of(made.name));
}

void Parser::implementation_members(Impl *i, Members &out)
{
    while (!at(TokenKind::RightBrace) && !at(TokenKind::End)) {
        Around around = Around::InherentImpl;
        if (i->trait_path)
            around = Around::TraitImpl;
        Attributes given = attributes(around);
        refuse_test(given);
        if (given.is_left_out) {
            skip_item();
            continue;
        }
        if (Stream outside; given.macro.macro) {
            if (enter_attribute(given, given.macro, outside)) {
                implementation_members(i, out);
                leave(outside);
            }
            continue;
        }
        const ItemStart start = begin_item();
        const Location starts = current.at;
        if (at_macro_call()) {
            ItemMacro call;
            if (enter_item_macro(call)) {
                implementation_members(i, out);
                leave_item_macro(call);
            }
            end_item(start);
            continue;
        }
        if (i->trait_path)
            refuse_visibility();
        Visibility visible = visibility();
        /* (specialization: only core has it) */
        const bool is_default =
            at_word("default") && ahead(1).kind != TokenKind::Not;
        if (is_default) {
            gate(current.at, "specialization",
                 "specialization is experimental");
            advance();
            i->is_default = true;
        }
        /* (a trait's: as visible as it) */
        if (i->trait_path)
            visible = {};
        if (at_delegation()) {
            const uint32_t first = out.functions.size();
            delegations({.at = current.at, .visibility = visible, .impl = i},
                        out.functions);
            for (uint32_t n = first; n < out.functions.size(); n++)
                for (uint32_t k = 0; k < n; k++)
                    if (out.functions[k]->name == out.functions[n]->name)
                        duplicate_member(*i, *out.functions[n],
                                         out.functions[n]->at);
            continue;
        }
        if (take(TokenKind::Type)) {
            Alias *a = associated_alias(false);
            a->is_default = is_default;
            if (end_item(start))
                continue;
            if (!i->trait_path)
                gate(a->at, "inherent_associated_types",
                     "inherent associated types are unstable");
            require_new(unit, *i, out.types, *a);
            if (a->opaque) {
                a->opaque->impl = i;
                unit.has_opaque_items = true;
            }
            out.types.push_back(a);
            continue;
        }
        if (at(TokenKind::Const) && ahead(1).kind == TokenKind::Identifier) {
            advance();
            auto *f = unit.pool.make<Function>();
            f->impl = i;
            f->visibility = visible;
            allows_conditional = false;
            Constant *c = associated_constant(f);
            allows_conditional = are_constant;
            c->is_default = is_default;
            if (end_item(start))
                continue;
            require_new(unit, *i, out.constants, *c);
            defined_by(given, f, nullptr);
            out.constants.push_back(c);
            continue;
        }
        Function qualified;
        if (at(TokenKind::Const) && are_constant && !i->trait_path)
            refuse(current.at, nullptr,
                   "redundant `const` fn marker in const impl");
        else if (at(TokenKind::Const) && i->trait_path)
            refuse(current.at, "E0379",
                   "functions in trait impls cannot be declared const");
        function_qualifiers(&qualified);
        if (i->trait_path)
            refuse_async(
                "async functions are not allowed in `const` trait impls");
        else
            refuse_async("async functions are not allowed in `const` impls");
        allows_conditional = qualified.is_constant || are_constant;
        is_in_impl = true;
        Function *f = function(false);
        is_in_impl = false;
        const bool has_header = !failed;
        allows_conditional = are_constant;
        f->visibility = visible;
        f->is_unsafe = qualified.is_unsafe;
        check_unsafe_code(given, *f, starts, true);
        make_compile_time(*f, given.is_compile_time || i->is_compile_time,
                          qualified.is_constant || are_constant);
        f->is_c = qualified.is_c;
        f->link_name = given.symbol_of(f->name);
        f->is_promotable = given.is_promotable;
        f->features = given.features;
        track(*f, given);
        f->never_panics = given.never_panics;
        f->is_naked = given.is_naked;
        refuse_naked(*f, given);
        f->must_use = given.must_use;
        f->is_unchecked = given.is_unchecked;
        f->placement = given.placement;
        f->was_safe = given.was_safe;
        f->inherits_overflow = given.inherits_overflow;
        f->is_inline = given.is_inline;
        if (given.is_main)
            unit.main = f;
        f->is_internal = given.is_internal;
        f->is_default = is_default;
        f->starts = starts;
        f->impl = i;
        if (end_item(start))
            continue;
        /* (`fn new new()`: it is not there) */
        if (!has_header)
            continue;
        require_new(unit, *i, out.functions, *f);
        defined_by(given, f, nullptr);
        out.functions.push_back(f);
    }
}

bool Parser::at_union() const
{
    return at_word("union") && ahead(1).kind == TokenKind::Identifier;
}

/* whether a statement is an item (reference.statements.item) */
bool Parser::at_item() const
{
    TokenKind after = ahead(1).kind;
    switch (current.kind) {
    case TokenKind::Fn:
    case TokenKind::Struct:
    case TokenKind::Enum:
    case TokenKind::Impl:
    case TokenKind::Trait:
    case TokenKind::Use:
    case TokenKind::Type:
    case TokenKind::Mod:
    case TokenKind::Pub:
    case TokenKind::Extern:
        return true;
    case TokenKind::Const:
        /* (a block or a closure, else) */
        return after != TokenKind::LeftBrace && after != TokenKind::OpenGroup &&
               after != TokenKind::Move && after != TokenKind::Or &&
               after != TokenKind::OrOr;
    case TokenKind::Static:
        return after != TokenKind::Move && after != TokenKind::Or &&
               after != TokenKind::OrOr;
    case TokenKind::Async:
        return after == TokenKind::Fn || after == TokenKind::Unsafe ||
               after == TokenKind::Extern ||
               (at_word_token(1, "gen") && ahead(2).kind == TokenKind::Fn);
    case TokenKind::Unsafe:
        return after == TokenKind::Fn || after == TokenKind::Impl ||
               after == TokenKind::Trait || after == TokenKind::Extern ||
               at_word_token(1, "auto");
    default:
        return at_union() || at_delegation() ||
               (at_word("gen") && after == TokenKind::Fn) ||
               (at_word("macro_rules") && after == TokenKind::Not &&
                ahead(2).kind == TokenKind::Identifier) ||
               ((at_word("macro") || at_word("auto") || at_word("default")) &&
                (after == TokenKind::Identifier || after == TokenKind::Trait ||
                 after == TokenKind::Impl || after == TokenKind::Unsafe));
    }
}

Parser::ItemStart Parser::begin_item()
{
    ItemStart start{.at = here(),
                    .depth = depth,
                    .inner_depth = inner_depth,
                    .scope = scope,
                    .functions = unit.functions.size(),
                    .adts = unit.adts.size(),
                    .traits = unit.traits.size(),
                    .impls = unit.impls.size(),
                    .refusals = unit.refusals.size(),
                    .constants = unit.constants.size(),
                    .aliases = unit.aliases.size(),
                    .lang_items = unit.lang_items.size(),
                    .may_be_refused = may_be_refused};
    may_be_refused = scope->in_core;
    return start;
}

bool Parser::end_item(const ItemStart &start)
{
    may_be_refused = start.may_be_refused;
    if (!is_refused)
        return false;
    is_refused = failed = false;
    go_back(start.at);
    depth = start.depth;
    inner_depth = start.inner_depth;
    scope = start.scope;
    impl_of = nullptr;
    opaques = nullptr;
    of_associated = nullptr;
    unit.functions.resize(start.functions);
    unit.adts.resize(start.adts);
    unit.traits.resize(start.traits);
    unit.impls.resize(start.impls);
    unit.refusals.resize(start.refusals);
    unit.constants.resize(start.constants);
    unit.aliases.resize(start.aliases);
    unit.lang_items.resize(start.lang_items);
    skip_item();
    return true;
}

void Parser::item(const Attributes &given)
{
    if (given.is_left_out) {
        skip_item();
        return;
    }
    const ItemStart start = begin_item();
    const bool did_allow = allows_overflow;
    allows_overflow = allows_overflow || given.allows_overflow;
    const uint32_t adts = unit.adts.size(), functions = unit.functions.size(),
                   constants = unit.constants.size();
    const bool was_conditional = std::exchange(allows_conditional, false);
    const uint32_t first = conditional.size();
    known_item(given);
    refuse_conditional(first);
    allows_conditional = was_conditional;
    if (given.dumps_variances.at && unit.adts.size() == adts)
        unit.error(given.dumps_variances, nullptr,
                   "the variances of what is no type are not supported yet");
    else if (given.dumps_variances.at)
        unit.adts.back()->dumps_variances = true;
    allows_overflow = did_allow;
    if (given.is_test_item && scope->nearest() == scope) {
        if (unit.functions.size() > functions)
            unit.test_items.push_back(
                {.module = scope, .name = unit.functions.back()->name});
        else if (unit.constants.size() > constants)
            unit.test_items.push_back(
                {.module = scope, .name = unit.constants.back()->name});
    }
    end_item(start);
}

/* at `impl(`: whether that is before a trait, and not `impl (A, B) { }` */
bool Parser::restricts_impls() const
{
    const TokenKind behind = tokens[closing(position + 1) + 1].kind;
    return behind == TokenKind::Trait || behind == TokenKind::Unsafe ||
           behind == TokenKind::Const || at_word_token(1, "auto") ||
           (behind == TokenKind::Identifier &&
            unit.is_named(tokens[closing(position + 1) + 1].name, "auto"));
}

void Parser::known_item(const Attributes &given)
{
    /* (`macro_rules! { }` calls a macro of that name) */
    if (at_word("macro_rules") && ahead(1).kind == TokenKind::Not &&
        (ahead(2).kind == TokenKind::Identifier || !opens(ahead(2).kind))) {
        macro_definition(given);
        return;
    }
    if (at_macro_call()) {
        ItemMacro call;
        if (is_for_later() || !enter_item_macro(call))
            return;
        while (!at(TokenKind::End))
            attributed_item();
        leave_item_macro(call);
        return;
    }
    if (!is_last && !matching && !scope->in_core && !scope->is_block &&
        has_later_member()) {
        auto *kept = unit.pool.make<Attributes>();
        *kept = given;
        read_later({.kind = UnreadBody::Kind::Items, .given = kept});
        skip_item();
        return;
    }
    const Location starts = current.at;
    convention_name = {};
    const bool is_public = at(TokenKind::Pub);
    Visibility visible = visibility();
    if (is_public && at_nameless_item())
        refuse(starts, "E0449", "visibility qualifiers are not permitted here");
    const bool is_reused = at_delegation();
    if (is_reused && ahead(1).kind != TokenKind::Impl &&
        ahead(1).kind != TokenKind::Unsafe &&
        ahead(1).kind != TokenKind::Const) {
        delegations({.at = current.at, .visibility = visible}, unit.functions);
        return;
    }
    reuses_impl = {};
    if (is_reused) {
        reuses_impl = current.at;
        begin_delegation();
    }
    /* impl(crate) const trait A: where it may be implemented
       (impl_restriction) */
    if (at(TokenKind::Impl) && ahead(1).kind == TokenKind::LeftParenthesis &&
        restricts_impls()) {
        gate(current.at, "impl_restriction",
             "`impl` restrictions are experimental");
        advance();
        skip_tree();
    }
    const TokenKind after = ahead(1).kind;
    if (at(TokenKind::Const) && after == TokenKind::LeftBrace) {
        /* const { }: `const _: () = { };` (const_block_items) */
        gate(current.at, "const_block_items",
             "const block items are experimental");
        auto *c = unit.pool.make<Constant>();
        advance();
        c->module = scope;
        c->at = current.at;
        c->is_block = true;
        c->annotation = unit.pool.make<TypeSyntax>();
        c->annotation->kind = TypeSyntax::Kind::Tuple;
        c->annotation->at = current.at;
        value_of(c);
        c->name = unit.intern("_");
        unit.constants.push_back(c);
        return;
    }
    /* what is there behind `const unsafe auto` */
    uint32_t behind = 1;
    if (after == TokenKind::Unsafe)
        behind++;
    if (ahead(behind).kind == TokenKind::Identifier &&
        ahead(behind + 1).kind == TokenKind::Trait)
        behind++;
    const TokenKind of = ahead(behind).kind;
    const bool is_constant = at(TokenKind::Const) &&
                             (of == TokenKind::Fn || of == TokenKind::Extern);
    if (is_constant)
        advance();
    /* (a trait or an impl whose functions constants may call) */
    are_constant = at(TokenKind::Const) &&
                   (of == TokenKind::Trait || of == TokenKind::Impl);
    if (are_constant && of != TokenKind::Impl)
        gate(current.at, "const_trait_impl",
             "const trait impls are experimental");
    if (are_constant)
        advance();
    if (at_word("macro")) {
        gate(starts, "decl_macro", "`macro` is experimental");
        item_macro(visible, given);
        return;
    }
    const bool is_partial =
        at_word("default") && (ahead(1).kind == TokenKind::Impl ||
                               ahead(1).kind == TokenKind::Unsafe);
    if (is_partial) {
        gate(current.at, "specialization", "specialization is experimental");
        advance();
    }
    coroutine_next = coroutine_word();
    bool is_unsafe = false;
    if (at(TokenKind::Unsafe)) {
        advance();
        is_unsafe = true;
    }
    bool is_auto = at_word("auto");
    if (is_auto) {
        gate(current.at, "auto_traits",
             "auto traits are experimental and possibly buggy");
        advance();
    }
    Convention convention;
    if (take(TokenKind::Extern)) {
        if (at(TokenKind::Crate)) {
            external_crate(visible, given);
            return;
        }
        if (behind_convention(0) == TokenKind::LeftBrace) {
            if (is_unsafe)
                unit.lint(Lint::UnsafeCode, starts,
                          "usage of an `unsafe extern` block");
            else if (unit.edition_at(starts, *scope) >= 2024)
                refuse(starts, nullptr, "extern blocks must be unsafe");
            else
                unit.lint(Lint::ExternWithoutUnsafe, starts,
                          "extern blocks should be unsafe");
            external_block();
            return;
        }
        convention = calling_convention();
    }
    if (at(TokenKind::Fn)) {
        allows_conditional = is_constant;
        Function *f = function(given.is_intrinsic || given.implementable.at.at);
        if (given.is_intrinsic)
            make_intrinsic(*f);
        f->visibility = visible;
        f->is_unsafe = is_unsafe;
        check_unsafe_code(given, *f, starts, false);
        make_compile_time(*f, given.is_compile_time, is_constant);
        if (f->rest && is_constant)
            gate(f->at, "const_c_variadic",
                 "c-variadic const function definitions are unstable");
        f->implementable = implementable(given, f, nullptr);
        /* (an intrinsic may be C's) */
        if (!given.is_intrinsic) {
            f->is_c = convention.is_c;
            f->is_unwinding = convention.is_unwinding;
            f->link_name = given.symbol_of(f->name);
        }
        f->is_promotable = given.is_promotable;
        f->features = given.features;
        track(*f, given);
        f->never_panics = given.never_panics;
        f->is_naked = given.is_naked;
        refuse_naked(*f, given);
        handler(*f, given);
        f->must_use = given.must_use;
        f->is_unchecked = given.is_unchecked;
        f->placement = given.placement;
        f->was_safe = given.was_safe;
        f->inherits_overflow = given.inherits_overflow;
        f->is_inline = given.is_inline;
        if (given.is_main)
            unit.main = f;
        defined_by(given, f, nullptr);
        f->is_internal = given.is_internal;
        f->starts = starts;
        f->constant_arguments = given.constant_arguments;
        f->immediate_bits = given.immediate_bits;
        if (f->constant_arguments)
            unit.entry(f->name).may_take_constant = true;
        /* (its own body only calls itself: the compiler makes it) */
        if (given.lang && (unit.is_named(given.lang, "drop_in_place") ||
                           unit.is_named(given.lang, "drop_glue")))
            f->intrinsic = Intrinsic::DropInPlace;
        if (given.lang && !scope->root()->has_own_core)
            unit.lang_items.push_back({.name = given.lang, .function = f});
        if (given.is_macro_function) {
            MacroFunction made = given.makes_macro;
            made.function = f;
            made.allowed = given.allowed;
            if (!made.name)
                made.name = f->name;
            unit.macro_functions.push_back(made);
        }
        /* (one in a function's body is not run: nothing names it) */
        if (given.is_test && scope->nearest() == scope) {
            auto *test = unit.pool.make<TestCase>();
            *test = given.test;
            f->test = test;
        } else if (given.is_test) {
            may_be_test(unit, *f);
        }
        if (f->has_self)
            misplaced_self(*f);
        unit.functions.push_back(f);
        return;
    }
    TokenKind kind = current.kind;
    switch (kind) {
    case TokenKind::Struct:
        advance();
        structure(visible, given, false);
        return;
    case TokenKind::Enum:
        advance();
        enumeration(visible, given);
        return;
    case TokenKind::Const:
        advance();
        constant(visible, given);
        return;
    case TokenKind::Static:
        advance();
        check_symbols(given, "static");
        constant(visible, given);
        if (is_unsafe && !given.implementable.at.at)
            unit.error(unit.constants.back()->at, nullptr,
                       "static items cannot be declared with `unsafe` safety "
                       "qualifier outside of `extern` block");
        unit.constants.back()->is_unsafe = is_unsafe;
        return;
    case TokenKind::Type:
        advance();
        unit.aliases.push_back(alias(false, visible));
        if (at(TokenKind::Where))
            unit.error(current.at, nullptr,
                       "where clauses are not allowed after the type for type "
                       "aliases");
        where_clause(unit.aliases[unit.aliases.size() - 1]->generics);
        expect(TokenKind::Semicolon);
        return;
    case TokenKind::Trait:
        advance();
        if (is_unsafe)
            unit.lint(Lint::UnsafeCode, starts,
                      "declaration of an `unsafe` trait");
        trait(visible, given);
        if (is_auto && are_constant)
            refuse(unit.traits[unit.traits.size() - 1]->at, nullptr,
                   "auto traits cannot be const");
        if (is_auto) {
            Trait &made = *unit.traits[unit.traits.size() - 1];
            made.marker = Marker::Always;
            made.is_auto = true;
            made.is_constant = false;
            check_auto_trait(made);
        }
        return;
    case TokenKind::Impl:
        advance();
        if (is_unsafe)
            unit.lint(Lint::UnsafeCode, starts,
                      "implementation of an `unsafe` trait");
        implementation(given, is_partial, given.is_reserved);
        return;
    case TokenKind::Mod:
        advance();
        module(visible, given);
        return;
    case TokenKind::Use:
        advance();
        use_declaration(visible);
        return;
    default:
        break;
    }
    if (at_union()) {
        advance();
        structure(visible, given, true);
        return;
    }
    fail("an item");
}

static bool may_begin_bound(const Token &t)
{
    switch (t.kind) {
    case TokenKind::Identifier:
    case TokenKind::Lifetime:
    case TokenKind::For:
    case TokenKind::Question:
    case TokenKind::LeftParenthesis:
    case TokenKind::Crate:
    case TokenKind::SelfValue:
    case TokenKind::SelfType:
    case TokenKind::Super:
    case TokenKind::Dollar:
        return true;
    default:
        return false;
    }
}

/* whether what follows t is a name */
static bool names(const Token &t)
{
    switch (t.kind) {
    case TokenKind::Fn:
    case TokenKind::Struct:
    case TokenKind::Enum:
    case TokenKind::Mod:
    case TokenKind::Trait:
    case TokenKind::Type:
    case TokenKind::Let:
    case TokenKind::Dot:
    case TokenKind::PathSeparator:
        return true;
    default:
        return false;
    }
}

List<Token> tokens_of(Unit &unit, uint32_t source, const Tokenizing &how)
{
    const uint32_t edition = how.edition;
    OwnedArray<Token> &made = unit.read_tokens;
    made.clear();
    tokenize(unit, unit.sources[source], made, how);
    /* reference.keywords.strict.edition2018 */
    if (edition < 2018)
        for (Token &t : made)
            if (t.kind == TokenKind::Async || t.kind == TokenKind::Await)
                t.kind = TokenKind::Identifier;
    /* reference.keywords.weak.dyn.edition2018: a word but before a bound */
    for (uint32_t i = 0; edition < 2018 && i + 1 < made.size(); i++)
        if (made[i].kind == TokenKind::Dyn &&
            (!may_begin_bound(made[i + 1]) || (i && names(made[i - 1]))))
            made[i].kind = TokenKind::Identifier;
    return unit.text(made);
}

Parser::Parser(Unit &crate_unit, OwnedArray<UnreadBody> &function_bodies,
               uint32_t source_number, Module *into, const Parser *includer)
    : unit(crate_unit), bodies(function_bodies), source(source_number),
      scope(into), outer(includer),
      tokens(
          tokens_of(crate_unit, source_number,
                    {.edition = into->edition,
                     .keeps_documentation =
                         !into->in_core && !crate_unit.macro_programs.empty()}))
{
    current = tokens[0];
    allows_overflow = into->root()->allows_overflow;
    if (includer)
        allows_overflow = includer->allows_overflow;
}

Parser::Parser(Unit &crate_unit, OwnedArray<UnreadBody> &function_bodies,
               const UnreadBody &body)
    : beside(body.beside), inside(body.inside), unit(crate_unit),
      bodies(function_bodies), source(0), scope(body.scope), outer(nullptr),
      tokens(body.tokens), current(tokens[body.position]),
      position(body.position), depth(body.depth), textual(body.textual),
      nested(body.nested), expansions(body.expansions), body_place(body.place),
      allows_overflow(body.allows_overflow)
{
}

/* the one of -Zcrate-attr.  false: #![cfg(...)] leaves the crate out */
bool Parser::crate_attribute()
{
    Attributes given;
    inner_attributes(given);
    allows_overflow = allows_overflow || given.allows_overflow;
    scope->no_prelude = scope->no_prelude || given.no_prelude;
    if (!at(TokenKind::End) && !unit.errors)
        unit.error(tokens[position].at, nullptr,
                   "unexpected token after a crate's attribute");
    return !given.is_left_out;
}

void Parser::file()
{
    Attributes given;
    Around around = Around::Crate;
    if (scope->parent)
        around = Around::InnerModule;
    inner_attributes(given, around);
    allows_overflow = allows_overflow || given.allows_overflow;
    scope->no_prelude = scope->no_prelude || given.no_prelude;
    keeps_macros = given.keeps_macros;
    /* #![cfg(...)]: the module is not there either */
    if (given.is_left_out)
        return;
    if (outer)
        unit.add(scope);
    if (!scope->parent && !scope->in_core)
        find_macro_crates();
    while (!at(TokenKind::End))
        attributed_item();
    if (scope == unit.root && !unit.ends.at && !failed) {
        unit.ends = current.at;
        if (position)
            unit.ends = {.at = tokens[position - 1].at.at +
                               tokens[position - 1].length};
    }
}

void Parser::function_body(Block &into, Function *function,
                           const Contract *contract)
{
    /* (a function in a function's body is as deep as it is written) */
    if (scope->in_core)
        lenient = &into;
    is_last = true;
    body_of = function;
    const Block *made = block();
    const char *refused = into.refused;
    into = *made;
    into.refused = refused;
    if (contract)
        contract_body(into, *contract);
    bool is_never = false;
    if (function)
        for (const Parameter &p : function->parameters)
            is_never = is_never || matches_nothing(*p.pattern);
    if (is_never) {
        OwnedArray<Statement> statements;
        statements.push_back(
            {.value = endless(into.at), .has_semicolon = true, .at = into.at});
        for (const Statement &s : into.statements)
            statements.push_back(s);
        into.statements = unit.pool.list(statements);
    }
    if (function && function->rest)
        begin_list(into, *function);
    if (function && function->coroutine != Coroutine::None)
        coroutine_body(into, *function);
}

void Parser::constant_value(Constant &of)
{
    Block refusal;
    if (scope->in_core)
        lenient = &refusal;
    is_last = true;
    const uint32_t start = position;
    of.value = expression();
    if (!failed)
        check_parentheses(start, of.value, Enclosed::Assigned);
    if (refusal.refused) {
        of.value = make(Expression::Kind::Block, of.at);
        of.value->block = unit.pool.make<Block>();
        of.value->block->at = of.at;
        of.value->block->scope = scope;
        of.value->block->refused = refusal.refused;
    }
    if (of.function)
        of.function->body->tail = of.value;
    if (!of.is_block && !at(TokenKind::Semicolon) && !at(TokenKind::Where))
        expect(TokenKind::Semicolon);
}

bool Parser::late_items(bool last, const Attributes *given)
{
    is_last = last;
    if (given) {
        if (!last && has_later_member())
            return false;
        item(*given);
        return true;
    }
    if (at(TokenKind::Hash)) {
        if (has_later_derive())
            return false;
        attributed_item();
        return true;
    }
    if (!last && calls_later_macro())
        return false;
    item({});
    return true;
}

/* the calls among a crate's items of macros that come later: one may define
   what another calls */
static void read_late_items(Unit &unit, OwnedArray<UnreadBody> &bodies)
{
    bool is_new = true, is_last = false;
    while (is_new || !is_last) {
        is_last = !is_new;
        is_new = false;
        for (uint32_t i = 0; i < bodies.size(); i++) {
            const UnreadBody body = bodies[i];
            if (body.kind != UnreadBody::Kind::Items ||
                !Parser(unit, bodies, body).late_items(is_last, body.given))
                continue;
            bodies[i].kind = UnreadBody::Kind::Read;
            is_new = true;
        }
        if (is_last)
            return;
    }
}

bool parse_crate_attribute(Unit &unit, std::string_view written, Module *root)
{
    const char *text =
        unit.pool.text("#![", 3, written.data(), written.size(), "]");
    OwnedArray<UnreadBody> bodies;
    const uint32_t source =
        unit.add_source("<crate attribute>", text, written.size() + 4);
    Parser of(unit, bodies, source, root, nullptr);
    of.beside = of.inside = "";
    return of.crate_attribute();
}

/* What refers to the tokens afterwards has its own: a macro_rules!, a type's
   constant as it is written, a body that is read late and a glob delegation */
void parse_crate(Unit &unit, uint32_t source, Module *root)
{
    Pool texts;
    Pool *const around = std::exchange(unit.texts, &texts);
    OwnedArray<UnreadBody> bodies;
    Parser file(unit, bodies, source, root, nullptr);
    file.beside = file.inside = directory_of(unit, unit.sources[source].path);
    unit.sources[source].crate = root;
    file.file();
    if (file.has_failed())
        unit.is_cut = true;
    if (!unit.is_cut)
        read_late_items(unit, bodies);
    read_bodies(unit, bodies);
    unit.texts = around;
    unit.without_conflict = nullptr; /* (another text may come there) */
}

static void read_now(Unit &unit, const UnreadBody &from)
{
    std::optional<LateItems> items;
    if (from.has_items)
        items.emplace(unit);
    OwnedArray<UnreadBody> bodies;
    Parser of(unit, bodies, from);
    if (from.constant)
        of.constant_value(*from.constant);
    else
        of.function_body(*from.into, from.function, from.contract);
    read_bodies(unit, bodies);
    if (items)
        collect_late_items(unit);
}

void read_body(Unit &unit, Function &f)
{
    if (f.constant)
        read_value(unit, *f.constant);
    if (const UnreadBody *from = std::exchange(f.unread, nullptr))
        read_now(unit, *from);
}

Expression *read_value(Unit &unit, Constant &c)
{
    if (const UnreadBody *from = std::exchange(c.unread, nullptr))
        read_now(unit, *from);
    return c.value;
}

/* (a body's own functions add theirs) */
void read_bodies(Unit &unit, OwnedArray<UnreadBody> &bodies)
{
    for (uint32_t i = 0; i < bodies.size(); i++) {
        const UnreadBody body = bodies[i];
        if (unit.has_conflict ||
            (body.kind == UnreadBody::Kind::Constant && unit.is_cut))
            continue;
        if (body.kind == UnreadBody::Kind::Function && body.function &&
            is_read_late(unit, body)) {
            body.function->unread = kept_body(unit, body);
        } else if (body.kind == UnreadBody::Kind::Function)
            Parser(unit, bodies, body)
                .function_body(*body.into, body.function, body.contract);
        else if (body.kind == UnreadBody::Kind::Constant &&
                 is_read_late(unit, body))
            body.constant->unread = kept_body(unit, body);
        else if (body.kind == UnreadBody::Kind::Constant)
            Parser(unit, bodies, body).constant_value(*body.constant);
    }
}

} // namespace rust

} // extern "C++"
