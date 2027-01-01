/*
 * lints.cpp: the lints' names and levels (lints.h).
 */
module;

#include <algorithm>
#include <array>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

struct LintRow {
    const char *name;
    Lint lint;
    LintLevel level;
    /* the group that has it, beside `warnings`; null: none */
    const char *group;
    const char *second_group = nullptr;
    const char *code = nullptr;
    /* it is looked for once all bodies are right */
    bool is_late = false;
};

static constexpr auto lints = std::to_array<LintRow>({
    {.name = "warnings",
     .lint = Lint::Warnings,
     .level = LintLevel::Warn,
     .group = nullptr},
    {.name = "unreachable_code",
     .lint = Lint::UnreachableCode,
     .level = LintLevel::Warn,
     .group = "unused"},
    {.name = "unreachable_patterns",
     .lint = Lint::UnreachablePatterns,
     .level = LintLevel::Warn,
     .group = "unused"},
    {.name = "unused_assignments",
     .lint = Lint::UnusedAssignments,
     .level = LintLevel::Warn,
     .group = "unused"},
    {.name = "unsafe_attr_outside_unsafe",
     .lint = Lint::UnsafeAttributes,
     .level = LintLevel::Allow,
     .group = "rust_2024_compatibility"},
    {.name = "ill_formed_attribute_input",
     .lint = Lint::IllFormedAttributes,
     .level = LintLevel::Deny,
     .group = nullptr},
    {.name = "unused_attributes",
     .lint = Lint::UnusedAttributes,
     .level = LintLevel::Warn,
     .group = "unused"},
    {.name = "unused_mut",
     .lint = Lint::UnusedMut,
     .level = LintLevel::Warn,
     .group = "unused"},
    {.name = "unused_variables",
     .lint = Lint::UnusedVariables,
     .level = LintLevel::Warn,
     .group = "unused"},
    {.name = "overflowing_literals",
     .lint = Lint::OverflowingLiterals,
     .level = LintLevel::Deny,
     .group = nullptr,
     .is_late = true},
    {.name = "arithmetic_overflow",
     .lint = Lint::ArithmeticOverflow,
     .level = LintLevel::Deny,
     .group = nullptr,
     .is_late = true},
    {.name = "invalid_doc_attributes",
     .lint = Lint::DocAttributes,
     .level = LintLevel::Warn,
     .group = nullptr},
    {.name = "unknown_crate_types",
     .lint = Lint::CrateTypes,
     .level = LintLevel::Deny,
     .group = nullptr},
    {.name = "no_mangle_const_items",
     .lint = Lint::NoMangleConstants,
     .level = LintLevel::Deny,
     .group = nullptr},
    {.name = "coherence_leak_check",
     .lint = Lint::CoherenceLeakCheck,
     .level = LintLevel::Warn,
     .group = nullptr},
    {.name = "ambiguous_glob_imports",
     .lint = Lint::AmbiguousGlobImports,
     .level = LintLevel::Deny,
     .group = nullptr},
    {.name = "non_camel_case_types",
     .lint = Lint::NonCamelCaseTypes,
     .level = LintLevel::Warn,
     .group = "nonstandard_style"},
    {.name = "non_snake_case",
     .lint = Lint::NonSnakeCase,
     .level = LintLevel::Warn,
     .group = "nonstandard_style",
     .is_late = true},
    {.name = "non_upper_case_globals",
     .lint = Lint::NonUpperCaseGlobals,
     .level = LintLevel::Warn,
     .group = "nonstandard_style",
     .is_late = true},
    {.name = "unused_must_use",
     .lint = Lint::UnusedMustUse,
     .level = LintLevel::Warn,
     .group = "unused",
     .is_late = true},
    {.name = "path_statements",
     .lint = Lint::PathStatements,
     .level = LintLevel::Warn,
     .group = "unused",
     .is_late = true},
    {.name = "unused_unsafe",
     .lint = Lint::UnusedUnsafe,
     .level = LintLevel::Warn,
     .group = "unused",
     .is_late = true},
    {.name = "unsafe_op_in_unsafe_fn",
     .lint = Lint::UnsafeInUnsafe,
     .level = LintLevel::Allow,
     .group = "rust_2024_compatibility",
     .code = "E0133"},
    {.name = "named_asm_labels",
     .lint = Lint::NamedAsmLabels,
     .level = LintLevel::Deny,
     .group = nullptr},
    {.name = "binary_asm_labels",
     .lint = Lint::BinaryAsmLabels,
     .level = LintLevel::Deny,
     .group = nullptr},
    {.name = "bindings_with_variant_name",
     .lint = Lint::VariantBindings,
     .level = LintLevel::Deny,
     .group = nullptr,
     .code = "E0170",
     .is_late = true},
    {.name = "dead_code",
     .lint = Lint::DeadCode,
     .level = LintLevel::Warn,
     .group = "unused",
     .is_late = true},
    {.name = "forbidden_lint_groups",
     .lint = Lint::ForbiddenGroups,
     .level = LintLevel::Warn,
     .group = nullptr},
    {.name = "missing_unsafe_on_extern",
     .lint = Lint::ExternWithoutUnsafe,
     .level = LintLevel::Allow,
     .group = "rust_2024_compatibility"},
    {.name = "unsafe_code",
     .lint = Lint::UnsafeCode,
     .level = LintLevel::Allow,
     .group = nullptr},
    {.name = "deprecated",
     .lint = Lint::Deprecated,
     .level = LintLevel::Warn,
     .group = nullptr},
    {.name = "unused_parens",
     .lint = Lint::UnusedParentheses,
     .level = LintLevel::Warn,
     .group = "unused"},
    {.name = "unused_comparisons",
     .lint = Lint::UnusedComparisons,
     .level = LintLevel::Warn,
     .group = nullptr,
     .is_late = true},
    {.name = "dropping_references",
     .lint = Lint::DroppingReferences,
     .level = LintLevel::Warn,
     .group = nullptr,
     .is_late = true},
    {.name = "dropping_copy_types",
     .lint = Lint::DroppingCopies,
     .level = LintLevel::Warn,
     .group = nullptr,
     .is_late = true},
    {.name = "forgetting_references",
     .lint = Lint::ForgettingReferences,
     .level = LintLevel::Warn,
     .group = nullptr,
     .is_late = true},
    {.name = "forgetting_copy_types",
     .lint = Lint::ForgettingCopies,
     .level = LintLevel::Warn,
     .group = nullptr,
     .is_late = true},
    {.name = "undropped_manually_drops",
     .lint = Lint::UndroppedManually,
     .level = LintLevel::Deny,
     .group = nullptr,
     .is_late = true},
    {.name = "unused_macros",
     .lint = Lint::UnusedMacros,
     .level = LintLevel::Warn,
     .group = "unused"},
    {.name = "unused_macro_rules",
     .lint = Lint::UnusedMacroRules,
     .level = LintLevel::Allow,
     .group = "unused"},
    {.name = "incomplete_include",
     .lint = Lint::IncompleteInclude,
     .level = LintLevel::Deny,
     .group = nullptr},
    {.name = "improper_ctypes",
     .lint = Lint::ImproperForeign,
     .level = LintLevel::Warn,
     .group = nullptr,
     .is_late = true},
    {.name = "improper_ctypes_definitions",
     .lint = Lint::ImproperDefined,
     .level = LintLevel::Warn,
     .group = nullptr,
     .is_late = true},
    {.name = "ellipsis_inclusive_range_patterns",
     .lint = Lint::RangesWithDots,
     .level = LintLevel::Warn,
     .group = nullptr},
    {.name = "unused_imports",
     .lint = Lint::UnusedImports,
     .level = LintLevel::Warn,
     .group = "unused",
     .is_late = true},
    {.name = "redundant_imports",
     .lint = Lint::RedundantImports,
     .level = LintLevel::Allow,
     .group = nullptr,
     .is_late = true},
    {.name = "unused_lifetimes",
     .lint = Lint::UnusedLifetimes,
     .level = LintLevel::Allow,
     .group = nullptr},
    {.name = "single_use_lifetimes",
     .lint = Lint::SingleUseLifetimes,
     .level = LintLevel::Allow,
     .group = nullptr},
    {.name = "must_not_suspend",
     .lint = Lint::MustNotSuspend,
     .level = LintLevel::Allow,
     .group = nullptr,
     .is_late = true},
    {.name = "unconditional_recursion",
     .lint = Lint::UnconditionalRecursion,
     .level = LintLevel::Warn,
     .group = nullptr,
     .is_late = true},
    {.name = "let_underscore_lock",
     .lint = Lint::LetUnderscoreLock,
     .level = LintLevel::Deny,
     .group = "let_underscore",
     .is_late = true},
    {.name = "long_running_const_eval",
     .lint = Lint::LongRunningConstant,
     .level = LintLevel::Deny,
     .group = nullptr,
     .is_late = true},
    {.name = "let_underscore_drop",
     .lint = Lint::LetUnderscoreDrop,
     .level = LintLevel::Allow,
     .group = "let_underscore",
     .is_late = true},
    {.name = "map_unit_fn",
     .lint = Lint::MapUnitFn,
     .level = LintLevel::Warn,
     .group = nullptr,
     .is_late = true},
    {.name = "for_loops_over_fallibles",
     .lint = Lint::ForLoopsOverFallibles,
     .level = LintLevel::Warn,
     .group = nullptr,
     .is_late = true},
    {.name = "dangling_pointers_from_temporaries",
     .lint = Lint::DanglingPointers,
     .level = LintLevel::Warn,
     .group = nullptr,
     .is_late = true},
    {.name = "renamed_and_removed_lints",
     .lint = Lint::RenamedLints,
     .level = LintLevel::Warn,
     .group = nullptr},
    {.name = "unknown_lints",
     .lint = Lint::UnknownLints,
     .level = LintLevel::Warn,
     .group = nullptr},
    {.name = "keyword_idents_2018",
     .lint = Lint::KeywordIdents2018,
     .level = LintLevel::Allow,
     .group = "keyword_idents",
     .second_group = "rust_2018_compatibility"},
    {.name = "keyword_idents_2024",
     .lint = Lint::KeywordIdents2024,
     .level = LintLevel::Allow,
     .group = "keyword_idents",
     .second_group = "rust_2024_compatibility"},
    {.name = "absolute_paths_not_starting_with_crate",
     .lint = Lint::AbsolutePaths,
     .level = LintLevel::Allow,
     .group = "rust_2018_compatibility"},
    {.name = "unused_extern_crates",
     .lint = Lint::UnusedExternCrates,
     .level = LintLevel::Allow,
     .group = "rust_2018_idioms",
     .is_late = true},
    {.name = "useless_deprecated",
     .lint = Lint::UselessDeprecated,
     .level = LintLevel::Deny,
     .group = nullptr},
    {.name = "mismatched_lifetime_syntaxes",
     .lint = Lint::MismatchedLifetimes,
     .level = LintLevel::Warn,
     .group = nullptr,
     .is_late = true},
    {.name = "meta_variable_misuse",
     .lint = Lint::MetaVariableMisuse,
     .level = LintLevel::Allow,
     .group = nullptr},
    {.name = "rust_2021_incompatible_closure_captures",
     .lint = Lint::NewerCaptures,
     .level = LintLevel::Allow,
     .group = "rust_2021_compatibility"},
    {.name = "while_true",
     .lint = Lint::WhileTrue,
     .level = LintLevel::Warn,
     .group = nullptr},
    {.name = "redundant_semicolons",
     .lint = Lint::RedundantSemicolons,
     .level = LintLevel::Warn,
     .group = "unused"},
    {.name = "ungated_async_fn_track_caller",
     .lint = Lint::UngatedAsyncTrackCaller,
     .level = LintLevel::Warn,
     .group = nullptr},
    {.name = "unconditional_panic",
     .lint = Lint::UnconditionalPanic,
     .level = LintLevel::Deny,
     .group = nullptr,
     .is_late = true},
});

/* a lint's own name, not a group's */
bool is_lint(std::string_view name)
{
    bool found = false;
    for (const LintRow &row : lints)
        found = found || name == row.name;
    return found && name != "warnings";
}

void lints_named(std::string_view name, OwnedArray<Lint> &out)
{
    if (const std::string_view *now = lint_renamed(name))
        name = *now;
    for (const LintRow &row : lints)
        if (name == row.name || (row.group && name == row.group) ||
            (row.second_group && name == row.second_group))
            out.push_back(row.lint);
}

/* the level that the innermost attribute around `at` gives the lint itself */
bool Unit::written_level(Lint lint, Location at, LintLevel &level) const
{
    for (;;) {
        const LintRange *found = nullptr;
        for (const LintRange &r : lint_ranges)
            if (r.lint == lint && r.expansion == at.expansion &&
                r.from <= at.at && at.at <= r.to &&
                (!found ||
                 (r.from >= found->from &&
                  (found->level != LintLevel::Forbid || found->is_group))))
                found = &r;
        if (found) {
            level = found->level;
            return true;
        }
        if (!at.expansion)
            return false;
        at = expansions[at.expansion].call;
    }
}

/* whether something asks for an error of it, somewhere */
bool Unit::may_deny(Lint lint) const
{
    bool may = false;
    for (const LintRange &r : lint_ranges)
        may = may || (r.lint == lint && r.level >= LintLevel::Deny);
    for (const CommandLevel &given : command_levels)
        may = may || (given.lint == lint && given.level >= LintLevel::Deny);
    return may;
}

LintLevel Unit::level_of(Lint lint, Location at) const
{
    LintLevel level = LintLevel::Warn;
    for (const LintRow &row : lints)
        if (row.lint == lint)
            level = row.level;
    for (const CommandLevel &given : command_levels)
        if (given.lint == lint)
            level = given.level;
    written_level(lint, at, level);
    /* (`forbid(warnings)` with an `allow` in it is only warned about) */
    if (level == LintLevel::Warn && lint != Lint::ForbiddenGroups) {
        for (const CommandLevel &given : command_levels)
            if (given.lint == Lint::Warnings)
                level = given.level;
        written_level(Lint::Warnings, at, level);
    }
    for (const CommandLevel &given : command_levels)
        if (given.lint == lint && given.is_final)
            level = given.level;
    return std::min(level, highest_level);
}

void Unit::lint(Lint lint, Location at, const char *format, ...)
{
    if (quiet || is_in_core(at) || is_of_library(at) ||
        (!has_levels && level_of(lint, at) < LintLevel::Deny))
        return;
    for (const FoundLint &before : found_lints)
        if (before.lint == lint && before.at.at == at.at &&
            before.at.expansion == at.expansion)
            return;
    std::array<char, 1024> message{};
    va_list arguments{};
    va_start(arguments, format);
    vsnprintf(message.data(), message.size(), format, arguments);
    va_end(arguments);
    const auto length = static_cast<uint32_t>(strlen(message.data())) + 1;
    found_lints.push_back({.lint = lint,
                           .at = at,
                           .message = lasting().list(message.data(), length)});
}

bool Unit::is_of_late_crate(uint32_t at) const
{
    for (const Places &crate : late_crates)
        if (crate.first <= at && at <= crate.last)
            return true;
    return false;
}

/* whether a macro of another crate wrote it */
bool Unit::is_of_library(Location at) const
{
    while (at.expansion) {
        const Expansion &by = expansions[at.expansion];
        if (by.macro->scope->root() != root)
            return true;
        at = by.call;
    }
    if (is_of_late_crate(at.at))
        return true;
    /* (what serves the macros of a crate, too) */
    return at.at < sources[main_source].base ||
           (own_source_end && at.at >= own_source_end);
}

static const LintRow &row_of(Lint lint)
{
    const LintRow *found = &lints[0];
    for (const LintRow &row : lints)
        if (row.lint == lint)
            found = &row;
    return *found;
}

static const char *level_name(LintLevel level)
{
    switch (level) {
    case LintLevel::Allow:
        return "allow";
    case LintLevel::Expect:
        return "expect";
    case LintLevel::Warn:
        return "warn";
    case LintLevel::Deny:
        return "deny";
    case LintLevel::Forbid:
        break;
    }
    return "forbid";
}

/* whether another attribute in the same place already asked for less: it is
   the one that is reported */
bool Unit::is_changed_before(const LintRange &r) const
{
    bool is_changed = false;
    for (const LintRange &before : lint_ranges)
        is_changed =
            is_changed ||
            (before.lint == r.lint && before.level < LintLevel::Deny &&
             before.expansion == r.expansion && before.from == r.from &&
             before.to == r.to && before.at.at < r.at.at);
    return is_changed;
}

/* `allow` and the like, where something around it says `forbid` */
void Unit::check_forbidden()
{
    OwnedArray<const LintRange *> forbids;
    for (const LintRange &r : lint_ranges)
        if (r.level == LintLevel::Forbid)
            forbids.push_back(&r);
    for (const LintRange &r : lint_ranges) {
        if (r.level >= LintLevel::Deny || !r.name)
            continue;
        bool is_forbidden = false, is_by_group = false;
        for (const LintRange *by : forbids)
            if ((by->lint == r.lint ||
                 (by->lint == Lint::Warnings &&
                  row_of(r.lint).level == LintLevel::Warn)) &&
                by->expansion == r.expansion && by->from <= r.from &&
                r.to <= by->to && by->at.at < r.at.at) {
                is_forbidden = true;
                is_by_group = by->is_group;
            }
        for (const CommandLevel &by : command_levels)
            if (by.lint == r.lint && by.level == LintLevel::Forbid) {
                is_forbidden = true;
                is_by_group = by.is_group;
            }
        if (!is_forbidden || is_changed_before(r))
            continue;
        constexpr const char *format =
            "%s(%.*s) incompatible with previous forbid";
        const char *level = level_name(r.level);
        if (is_by_group)
            lint(Lint::ForbiddenGroups, r.at, format, level, length_of(r.name),
                 text_of(r.name));
        else
            error(r.at, "E0453", format, level, length_of(r.name),
                  text_of(r.name));
    }
}

void Unit::report_lints()
{
    check_forbidden();
    for (const UnstableLint &l : unstable_lints)
        if (!has_feature(*root, l.feature))
            lint(Lint::UnknownLints, l.at, "unknown lint: `%.*s`",
                 length_of(l.name), text_of(l.name));
    const bool is_right = !errors;
    for (const FoundLint &found : found_lints) {
        const std::string_view *feature = lint_feature(row_of(found.lint).name);
        if (feature && !has_feature(*root, *feature))
            continue;
        if ((!is_right && row_of(found.lint).is_late) ||
            is_of_library(found.at) ||
            level_of(found.lint, found.at) < LintLevel::Deny)
            continue;
        Location at = found.at;
        if (found.shown.at)
            at = found.shown;
        error(at, row_of(found.lint).code, "%s", found.message.items);
    }
}

} // namespace rust

} // extern "C++"
