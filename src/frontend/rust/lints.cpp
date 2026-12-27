/*
 * lints.cpp: the lints' names and levels (lints.h).
 */
#include "lints.h"
#include "macros.h"
#include "unit.h"

#include <array>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace rust
{

struct LintRow {
    const char *name;
    Lint lint;
    LintLevel level;
    /* the group that has it, beside `warnings`; null: none */
    const char *group;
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
     .group = nullptr},
    {.name = "arithmetic_overflow",
     .lint = Lint::ArithmeticOverflow,
     .level = LintLevel::Deny,
     .group = nullptr},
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
    {.name = "ambiguous_glob_imports",
     .lint = Lint::AmbiguousGlobImports,
     .level = LintLevel::Deny,
     .group = nullptr},
    {.name = "unconditional_panic",
     .lint = Lint::UnconditionalPanic,
     .level = LintLevel::Deny,
     .group = nullptr},
});

void lints_named(const Unit &unit, Name name, OwnedArray<Lint> &out)
{
    for (const LintRow &row : lints)
        if (unit.is_named(name, row.name) ||
            (row.group && unit.is_named(name, row.group)))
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
                (!found || r.from >= found->from))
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

LintLevel Unit::level_of(Lint lint, Location at) const
{
    LintLevel level = LintLevel::Warn;
    for (const LintRow &row : lints)
        if (row.lint == lint)
            level = row.level;
    written_level(lint, at, level);
    if (level == LintLevel::Warn)
        written_level(Lint::Warnings, at, level);
    return level;
}

void Unit::lint(Lint lint, Location at, const char *format, ...)
{
    if (quiet || is_of_library(at) ||
        (!has_levels && level_of(lint, at) < LintLevel::Deny))
        return;
    for (const FoundLint &before : found_lints)
        if (before.lint == lint && before.at.at == at.at &&
            before.at.expansion == at.expansion)
            return;
    std::array<char, 1024> message{};
    va_list arguments;
    va_start(arguments, format);
    vsnprintf(message.data(), message.size(), format, arguments);
    va_end(arguments);
    const auto length = static_cast<uint32_t>(strlen(message.data())) + 1;
    found_lints.push_back(
        {.lint = lint, .at = at, .message = pool.list(message.data(), length)});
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
    return at.at < sources[main_source].base;
}

void Unit::report_lints()
{
    /* (it is looked for once all bodies are right) */
    const bool is_right = !errors;
    for (const FoundLint &found : found_lints)
        if ((is_right || (found.lint != Lint::OverflowingLiterals &&
                          found.lint != Lint::ArithmeticOverflow &&
                          found.lint != Lint::UnconditionalPanic)) &&
            level_of(found.lint, found.at) >= LintLevel::Deny)
            error(found.at, nullptr, "%s", found.message.items);
}

} // namespace rust
