/*
 * lints.h: what is right but looks wrong, and how much a program minds: the
 * attributes allow, expect, warn, deny and forbid
 * (reference.attributes.diagnostics.lint).
 *
 * What a lint finds is kept until the crate is checked, and is an error where
 * its level is `deny` or `forbid`.  What would be a warning is not shown.
 */
#ifndef VCC_FRONTEND_RUST_LINTS_H
#define VCC_FRONTEND_RUST_LINTS_H

#include "syntax.h"

namespace rust
{

enum class Lint : uint8_t {
    /* every lint that warns: a level for it is one for them */
    Warnings,
    UnreachableCode,
    UnreachablePatterns,
    UnusedAssignments,
    UnusedAttributes,
    UnsafeAttributes,
    IllFormedAttributes,
    UnusedMut,
    UnusedVariables,
    OverflowingLiterals,
    ArithmeticOverflow,
    UnconditionalPanic,
    CrateTypes,
    DocAttributes,
    NoMangleConstants,
    AmbiguousGlobImports,
    NonCamelCaseTypes,
    NonSnakeCase,
    NonUpperCaseGlobals,
    UnusedMustUse,
    PathStatements,
    UnusedUnsafe,
    UnsafeInUnsafe,
    VariantBindings,
    WhileTrue,
    RedundantSemicolons,
    DeadCode,
    ForbiddenGroups,
    UnusedParentheses,
    RangesWithDots,
    ExternWithoutUnsafe,
    ImproperForeign,
    ImproperDefined,
    UnusedComparisons,
    DroppingReferences,
    DroppingCopies,
    ForgettingReferences,
    ForgettingCopies,
    UndroppedManually,
    UnusedMacros,
    UnusedMacroRules,
    UnsafeCode,
    Deprecated,
};

enum class LintLevel : uint8_t { Allow, Expect, Warn, Deny, Forbid };

/* #[deny(unused)]: from its item's first token to its last */
struct LintRange {
    Lint lint = Lint::Warnings;
    LintLevel level = LintLevel::Warn;
    uint32_t expansion = 0;
    uint32_t from = 0, to = 0;
    /* what the attribute names, and whether that is a group */
    Location at;
    Name name;
    bool is_group = false;
};

/* one that the command line gives */
struct CommandLevel {
    Lint lint = Lint::Warnings;
    LintLevel level = LintLevel::Warn;
    bool is_final = false; /* no attribute changes it */
    bool is_group = false; /* as LintRange's */
};

struct FoundLint {
    Lint lint = Lint::Warnings;
    Location at;
    List<char> message;
};

class Unit;

/* the lints that a name in an attribute stands for: itself, or a group's */
bool is_lint(std::string_view name);
void lints_named(std::string_view name, OwnedArray<Lint> &out);

} // namespace rust

#endif
