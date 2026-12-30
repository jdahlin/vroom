/*
 * clang-warnings.cpp: warnings about the command line itself: options that change
 * nothing, or not what they should (clang-reading.h).
 */
#include <array>

#include "clang-reading.h"
#include "text.h"

namespace command::clang
{

using vroom::Action;
using vroom::Severity;

/* What the command says of `group`, by its last word on it: whether its
   warnings are on, and are errors */
struct WarningChoiceResult {
    bool on = true;
    bool is_error = false;
};
static WarningChoiceResult warning_find(const Reading &reading,
                                        std::string_view group)
{
    using vroom::WarningState;
    bool on = true, all_are_errors = false;
    std::optional<bool> is_error;
    for (const vroom::WarningChoice &choice : reading.warnings) {
        const bool is_all = choice.group.empty();
        if (!is_all && choice.group != group)
            continue;
        const bool raises = choice.state == WarningState::Error;
        if (is_all) {
            all_are_errors = raises;
            continue;
        }
        if (raises || choice.state == WarningState::NotError)
            is_error = raises;
        if (choice.state != WarningState::NotError)
            on = choice.state != WarningState::Off;
    }
    return {.on = on, .is_error = is_error.value_or(all_are_errors)};
}

/* a warning about the command line; after the last word, since any of them may
   turn it off */
static void warn(Reading &reading, std::string_view group, std::string_view id,
                 std::initializer_list<std::string_view> parts)
{
    const WarningChoiceResult choice = warning_find(reading, group);
    if (!choice.on || reading.diagnostics().warnings_off)
        return;
    vroom::Storage text;
    reading.command.diagnostics.add(
        {.severity = choice.is_error ? Severity::Error : Severity::Warning,
         .id = id,
         .message = text.text_join(parts),
         .group = group,
         .raised_to_error = choice.is_error});
}

static constexpr std::string_view unused_group = "unused-command-line-argument";

void ignored_options_warn(Reading &reading)
{
    for (const std::string_view word : reading.ignored_optimizations)
        warn(reading, "ignored-optimization-argument",
             "warn_drv_optimization_flag_not_supported",
             {"optimization flag '", word, "' is not supported"});
    if (reading.unused_quiet)
        return;
    if (!reading.language_word.empty() && !reading.invocation.inputs.empty())
        warn(reading, unused_group, "warn_drv_unused_x",
             {"'-x ", reading.language_word,
              "' after last input file has no effect"});
    for (const std::string_view word : reading.unused_words)
        warn(reading, unused_group, "warn_drv_unused_argument",
             {"argument unused during compilation: '", word, "'"});
}

/* -W[no-][error=]NAME[=VALUE], of a name that no warning has.  Of clang's, few
   have a value */
static bool is_warning_word(std::string_view word)
{
    std::string_view name = text_after(word, 2);
    if (name.starts_with("no-"))
        name = text_after(name, 3);
    if (name.empty() || name == "error" || name == "all" || name == "extra" ||
        name == "everything")
        return true;
    if (name.starts_with("error="))
        name = text_after(name, 6);
    const size_t equals = name.find('=');
    if (equals == name.npos)
        return vroom::warning_group_known(name);
    name = text_first(name, equals);
    return name == "frame-larger-than" || name == "larger-than" ||
           name == "format";
}

void unknown_warnings_warn(Reading &reading)
{
    for (const std::string_view word : reading.warning_words)
        if (!is_warning_word(word))
            warn(reading, "unknown-warning-option",
                 "warn_unknown_warning_option",
                 {"unknown warning option '", word, "'"});
}

static void unimplemented_warn_one(Reading &reading,
                                   std::initializer_list<std::string_view> word,
                                   std::string_view effect)
{
    vroom::Storage text;
    warn(reading, unused_group, "warn_not_implemented",
         {text.text_join(word), " is not implemented yet: ", effect});
}

/* -Wthread-safety and its first part, by the last word on each */
static void lock_analysis_find(Reading &reading)
{
    using vroom::WarningState;
    static constexpr std::array<std::string_view, 2> words = {
        "-Wthread-safety", "-Wthread-safety-analysis"};
    for (const std::string_view word : words) {
        bool on = false;
        for (const vroom::WarningChoice &choice : reading.warnings)
            if (choice.group == text_after(word, 2) &&
                choice.state != WarningState::NotError)
                on = choice.state != WarningState::Off;
        if (on)
            reading.unimplemented
                .words[static_cast<size_t>(Unimplemented::LockAnalysis)] = word;
    }
}

void unimplemented_warn(Reading &reading)
{
    if (reading.unused_quiet || reading.invocation.action == Action::Check)
        return;
    const vroom::CodegenSettings &settings = reading.settings();
    const bool checks_bounds = settings.array_bounds_checked &&
                               settings.failed_check_traps &&
                               !has_c_source(reading);
    UnimplementedOptions &asked = reading.unimplemented;
    /* C's alone: tentative definitions, the attribute randomize_layout; and
       C++ parses the attributes of locks, whose analysis many a project of it
       asks for everywhere with -Werror */
    if (has_c_source(reading)) {
        lock_analysis_find(reading);
    } else {
        asked.words[static_cast<size_t>(Unimplemented::CommonSymbols)] = {};
        asked.words[static_cast<size_t>(Unimplemented::LayoutSeed)] = {};
    }
    if (settings.debug.level == vroom::DebugInfo::None)
        asked.words[static_cast<size_t>(Unimplemented::DebugPrefixes)] = {};
    for (size_t i = 0; i < unimplemented_count; i++)
        if (!asked.words[i].empty())
            unimplemented_warn_one(reading, {asked.words[i]},
                                   unimplemented_effects[i]);
    /* (the first name is "undefined", which array-bounds is a part of) */
    for (size_t i = 0; i < sanitizer_names.size(); i++)
        if (asked.sanitizers[i])
            unimplemented_warn_one(reading, {"-fsanitize=", sanitizer_names[i]},
                                   !i && checks_bounds
                                       ? "only array bounds are checked"
                                       : "nothing is checked");
    /* (made in C++ alone, and only as traps) */
    std::string_view missing;
    if (!settings.failed_check_traps)
        missing = "without -fsanitize-trap=array-bounds nothing is checked";
    else if (has_c_source(reading))
        missing = "in C nothing is checked";
    if (settings.array_bounds_checked && !asked.sanitizers[0] &&
        !missing.empty())
        unimplemented_warn_one(reading, {"-fsanitize=array-bounds"}, missing);
}

} // namespace command::clang
