/*
 * warning-policy.h: how severe the command line and the pragmas make a
 * diagnostic.
 *
 * Purpose: one answer for C, C++ and the preprocessor.  A diagnostic says what
 * it is by itself (Nature); clang's table of groups says what reaches it.
 * Boundary: which pragmas are in effect at a place is the caller's to know
 * (Engine by location, the C++ front end by token), and so is whether that
 * place is in a system header.
 * Lifetime: the settings are in the region that warning_policy_make is given,
 * and their names are those of the options.
 */
#ifndef VCC_DIAG_WARNING_POLICY_H
#define VCC_DIAG_WARNING_POLICY_H

#include <stdint.h>
#include <string_view>

#include "common/region.h"
#include "common/span.h"
#include "diag/warning-choice.h"

namespace diag
{

enum class Severity : uint8_t { Ignored, Note, Remark, Warning, Error, Fatal };

/* clang's classes: Extension is off until -pedantic, ExtensionWarning is on,
   and -pedantic-errors makes errors of both */
enum class DiagnosticClass : uint8_t {
    Error,
    Warning,
    Extension,
    ExtensionWarning,
    Note,
    Remark
};
enum class DefaultMapping : uint8_t { Ignore, Warning, Error, Fatal, None };

/* what a diagnostic is before the options and pragmas: all they go by */
struct Nature {
    DiagnosticClass kind;
    DefaultMapping mapping;
    const char *group; /* its -W group; "": none */
};

/* a warning that is on; of no group, only -w, -Werror and -Weverything are
   about it */
constexpr Nature warning_of(const char *group = "")
{
    return {.kind = DiagnosticClass::Warning,
            .mapping = DefaultMapping::Warning,
            .group = group};
}
/* ... that is off until an option asks for it */
constexpr Nature quiet_warning_of(const char *group)
{
    return {.kind = DiagnosticClass::Warning,
            .mapping = DefaultMapping::Ignore,
            .group = group};
}
/* ... that is an error until an option says otherwise */
constexpr Nature default_error_of(const char *group)
{
    return {.kind = DiagnosticClass::Warning,
            .mapping = DefaultMapping::Error,
            .group = group};
}
constexpr Nature extension_of(const char *group)
{
    return {.kind = DiagnosticClass::Extension,
            .mapping = DefaultMapping::Ignore,
            .group = group};
}
constexpr Nature extension_warning_of(const char *group)
{
    return {.kind = DiagnosticClass::ExtensionWarning,
            .mapping = DefaultMapping::Warning,
            .group = group};
}

/* a -W group named by an option, a pragma or a diagnostic */
struct WarningGroup {
    static constexpr uint16_t no_row = UINT16_MAX;

    std::string_view name;
    /* its row of diag::diagnostic_groups; no_row: "everything", or no
       group of clang's */
    uint16_t row = no_row;
};
WarningGroup warning_group_find(std::string_view name);

/* what the command line says of the warnings, made ready to be asked */
struct WarningPolicy {
    struct Setting {
        WarningGroup group;
        WarningState state{};
    };
    bool pedantic = false;
    bool pedantic_errors = false;
    bool warnings_as_errors = false;
    bool no_warnings = false;
    common::VspanRange<const Setting> settings; /* in order */
};

struct Options;
WarningPolicy warning_policy_make(const Options &options,
                                  common::Region *region);

/* whether -W<group> is about such a diagnostic: its group, one that has it
   (-Wall reaches -Wcomment through -Wmost), or "everything"; "pedantic" has
   every extension that is off by default */
bool group_reaches(const WarningGroup &group, const Nature &nature);
/* the command line's severity */
Severity policy_severity(const WarningPolicy &policy, const Nature &nature);
/* ... where the last pragma that reaches the diagnostic says `mapped` */
Severity pragma_severity(const WarningPolicy &policy, const Nature &nature,
                         Severity mapped);
/* some diagnostic of class Extension may be on */
bool policy_has_extensions(const WarningPolicy &policy);

} // namespace diag
#endif
