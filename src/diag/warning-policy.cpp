/* How severe the command line makes a diagnostic (diag/warning-policy.h). */
module;

#include <algorithm>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include "diag/diagnostic-groups.h"

module diag;

import :internal;

extern "C++" {

namespace diag
{

/* clang's -Weverything: every warning, and no group itself */
static constexpr std::string_view every_group = "everything";
static constexpr std::string_view pedantic_group = "pedantic";

WarningGroup warning_group_find(std::string_view name)
{
    size_t first = 0, end = diag::diagnostic_groups.size();
    while (first < end) {
        const size_t middle = (first + end) / 2;
        const int order = name.compare(diag::diagnostic_groups[middle].name);
        if (!order)
            return {.name = diag::diagnostic_groups[middle].name,
                    .row = static_cast<uint16_t>(middle)};
        if (order < 0)
            end = middle;
        else
            first = middle + 1;
    }
    return {.name = name};
}

/* `row` is `of`, or one that it turns on */
static bool has_row(uint16_t of, uint16_t row)
{
    if (of == row)
        return true;
    const diag::DiagnosticGroupDescription &group = diag::diagnostic_groups[of];
    const uint16_t *first =
        diag::diagnostic_group_members.data() + group.first_member;
    return std::binary_search(first, first + group.member_count, row);
}

/* with `own`, the row of nature's group */
static bool reaches(const WarningGroup &group, const Nature &nature,
                    const WarningGroup &own)
{
    if (group.name == every_group)
        return true;
    if (group.name == pedantic_group &&
        nature.kind == DiagnosticClass::Extension &&
        nature.mapping == DefaultMapping::Ignore)
        return true;
    if (group.row == WarningGroup::no_row || own.row == WarningGroup::no_row)
        return group.name == own.name;
    return has_row(group.row, own.row);
}

bool group_reaches(const WarningGroup &group, const Nature &nature)
{
    return reaches(group, nature, warning_group_find(nature.group));
}

WarningPolicy warning_policy_make(const Options &options,
                                  common::Region *region)
{
    WarningPolicy policy;
    policy.no_warnings = options.warnings_off;
    policy.pedantic_errors = options.pedantic_errors;
    policy.pedantic = options.pedantic_errors;
    if (options.warnings.empty())
        return policy;
    auto *settings = static_cast<WarningPolicy::Setting *>(common::region_alloc(
        region, options.warnings.size() * sizeof(WarningPolicy::Setting)));
    size_t count = 0;
    for (const WarningChoice &choice : options.warnings) {
        const bool is_error = choice.state == WarningState::Error;
        if (choice.group.empty() &&
            (is_error || choice.state == WarningState::NotError))
            policy.warnings_as_errors = is_error;
        else if (choice.group == pedantic_group &&
                 choice.state == WarningState::On)
            policy.pedantic = true;
        else if (choice.group == pedantic_group && is_error &&
                 options.pedantic_errors)
            ; /* (-pedantic-errors: it overrules no -Wno-GROUP) */
        /* (-Wformat=2: a group with a value is none of these) */
        else if (choice.state != WarningState::On ||
                 !choice.group.contains('='))
            settings[count++] = {
                .group = warning_group_find(
                    choice.group.empty() ? every_group : choice.group),
                .state = choice.state};
    }
    policy.settings = common::vspan(settings, count);
    return policy;
}

static Severity default_severity(DefaultMapping mapping)
{
    switch (mapping) {
    case DefaultMapping::Ignore:
        return Severity::Ignored;
    case DefaultMapping::Warning:
        return Severity::Warning;
    case DefaultMapping::Error:
        return Severity::Error;
    case DefaultMapping::Fatal:
        return Severity::Fatal;
    case DefaultMapping::None:
        break;
    }
    return Severity::Note;
}

/* (clang's DefaultWarnNoWerror: only -Werror=#pragma-messages makes what the
   source tells its reader an error) */
static bool stays_warning(const Nature &nature)
{
    return !strcmp(nature.group, "#pragma-messages");
}

Severity policy_severity(const WarningPolicy &policy, const Nature &nature)
{
    Severity severity = default_severity(nature.mapping);
    if (nature.kind == DiagnosticClass::Error)
        return severity;
    if (nature.mapping == DefaultMapping::None)
        return nature.kind == DiagnosticClass::Remark ? Severity::Ignored
                                                      : Severity::Note;
    bool is_chosen = false; /* on or off by name */
    bool is_error = false, is_no_error = false;
    WarningGroup own;
    if (!policy.settings.empty())
        own = warning_group_find(nature.group);
    for (const WarningPolicy::Setting &setting : policy.settings) {
        if (!reaches(setting.group, nature, own))
            continue;
        switch (setting.state) {
        case WarningState::Error:
            is_error = true, is_no_error = false;
            if (severity == Severity::Ignored)
                severity = Severity::Warning;
            break;
        case WarningState::NotError:
            is_error = false, is_no_error = true;
            break;
        case WarningState::On:
            is_chosen = true;
            if (severity == Severity::Ignored)
                severity = Severity::Warning;
            break;
        case WarningState::Off:
            is_chosen = true;
            severity = Severity::Ignored;
            break;
        }
    }
    if (is_no_error && severity == Severity::Error)
        severity = Severity::Warning;
    if (!is_chosen && (nature.kind == DiagnosticClass::Extension ||
                       nature.kind == DiagnosticClass::ExtensionWarning)) {
        if (policy.pedantic_errors && !is_no_error)
            severity = Severity::Error;
        else if (policy.pedantic && severity == Severity::Ignored)
            severity = Severity::Warning;
    }
    if (severity != Severity::Warning)
        return severity;
    if (policy.no_warnings)
        return Severity::Ignored;
    if (is_error ||
        (policy.warnings_as_errors && !is_no_error && !stays_warning(nature)))
        return Severity::Error;
    return severity;
}

Severity pragma_severity(const WarningPolicy &policy, const Nature &nature,
                         Severity mapped)
{
    /* clang's -w: "all messages which are not Error/Fatal by default
       (disregarding attempts to upgrade severity ...)", and those mapped to a
       warning */
    if (policy.no_warnings && (mapped == Severity::Warning ||
                               nature.mapping != DefaultMapping::Error))
        return Severity::Ignored;
    return mapped;
}

bool policy_has_extensions(const WarningPolicy &policy)
{
    if (policy.pedantic)
        return true;
    for (const WarningPolicy::Setting &setting : policy.settings)
        if (setting.state == WarningState::On ||
            setting.state == WarningState::Error)
            return true;
    return false;
}

} // namespace diag

} // extern "C++"
