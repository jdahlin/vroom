#ifndef VCC_PORT_COMMAND_LINE_HELP_H
#define VCC_PORT_COMMAND_LINE_HELP_H
/*
 * The --help text of a tool, printed from its option table (common/cmdlib.h).
 */
#include <stdio.h>

#include "common/cmdlib.h"

namespace port
{

static inline void cmdlib_print_help(const char *usage,
                                     const common::CmdlibOption *options)
{
    puts(usage);
    puts("  --help\n      Show available options.");
    for (const common::CmdlibOption *o = options; o->spelling; o++) {
        printf("  %s", o->spelling);
        if (o->metavar && !o->attached)
            putchar(' ');
        if (o->metavar)
            printf("%s", o->metavar);
        printf("\n      %s\n", o->description);
    }
}

} // namespace port
#endif
