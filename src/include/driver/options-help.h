/*
 * options-help.h: the compiler driver's --help text, generated from the
 * driver's option table grouped by category.
 */
#ifndef VCC_COMPILER_OPTIONS_HELP_H
#define VCC_COMPILER_OPTIONS_HELP_H

#include <stddef.h>
#include <stdio.h>

namespace driver
{

enum class OptionGroup {
    Modes,
    Preprocessor,
    Language,
    C,
    Cxx,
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

/* Return the driver's option metadata table for programmatic inspection. */
const OptionHelp *compiler_options_table(size_t *count);

/* Print formatted compiler options to out (default stdout).  When show_hidden
   is true, internal developer/IR options are included as well. */
void compiler_options_print(bool show_hidden = false, FILE *out = stdout);

} // namespace driver
#endif
