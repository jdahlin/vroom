/*
 * options-help.h: the compiler driver's --help text, generated from the
 * driver's option table grouped by category.
 */
#ifndef VCC_COMPILER_OPTIONS_HELP_H
#define VCC_COMPILER_OPTIONS_HELP_H

namespace driver
{

enum class OptionGroup {
    Modes,
    Preprocessor,
    Language,
    Diagnostics,
    Optimization,
    Target,
    Debug,
    Pch,
    Link,
    Developer,
};

struct OptionHelp {
    OptionGroup group;
    const char *spelling;
    const char *metavar;
    const char *description;
    bool hidden;
};

/* Print formatted compiler options to stdout.  When show_hidden is true,
   internal developer/IR options are included as well. */
void compiler_options_print(bool show_hidden = false);

} // namespace driver
#endif
