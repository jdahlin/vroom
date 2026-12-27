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
};

enum class LintLevel : uint8_t { Allow, Expect, Warn, Deny, Forbid };

/* #[deny(unused)]: from its item's first token to its last */
struct LintRange {
    Lint lint = Lint::Warnings;
    LintLevel level = LintLevel::Warn;
    uint32_t expansion = 0;
    uint32_t from = 0, to = 0;
};

struct FoundLint {
    Lint lint = Lint::Warnings;
    Location at;
    List<char> message;
};

class Unit;

/* the lints that a name in an attribute stands for: itself, or a group's */
void lints_named(const Unit &unit, Name name, OwnedArray<Lint> &out);

} // namespace rust

#endif
