/*
 * cmdlib.h: the command-line options of a small tool (vnm, vobjcopy, ...):
 * a table of exact spellings matched against argv, an option's operand
 * attached, in the next argument or (for a long option) after `=`, and the --help text from the table.
 */
#ifndef VCC_COMMON_CMDLIB_H
#define VCC_COMMON_CMDLIB_H

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

namespace common
{

/* Exact spellings preserve driver dialects such as "-gdwarf-4". A metavar
 * denotes one operand, either attached to the spelling or in the next argv. */
struct CmdlibOption {
    int id;
    const char *spelling, *metavar, *description;
    bool attached;
};

static inline int cmdlib_match(const common::CmdlibOption *options, int argc,
                               char **argv, const char **value)
{
    if (value)
        *value = nullptr;
    if (argc <= 0)
        return 0;
    for (const common::CmdlibOption *o = options; o->spelling; o++) {
        if (o->attached) {
            size_t n = strlen(o->spelling);
            if (strncmp(argv[0], o->spelling, n))
                continue;
            if (value)
                *value = argv[0] + n;
        } else {
            size_t n = strlen(o->spelling);
            if (o->metavar && !strncmp(argv[0], o->spelling, n) &&
                argv[0][n] == '=' && argv[0][0] == '-' && argv[0][1] == '-') {
                if (value) /* --name=VALUE */
                    *value = argv[0] + n + 1;
                return o->id;
            }
            if (strcmp(argv[0], o->spelling) || (o->metavar && argc < 2))
                continue;
            if (value && o->metavar)
                *value = argv[1];
        }
        return o->id;
    }
    return 0;
}

static inline void cmdlib_print_help(const char *usage,
                                     const common::CmdlibOption *options)
{
    puts(usage);
    puts("  --help\n      Show available options.");
    for (const common::CmdlibOption *o = options; o->spelling; o++)
        fprintf(stdout, "  %s%s%s\n      %s\n", o->spelling,
                o->metavar && !o->attached ? " " : "",
                o->metavar ? o->metavar : "", o->description);
}

/* Return the operand of NAME=VALUE or NAME VALUE, advancing only for the latter. */
static inline const char *cmdlib_value(const char *name, int argc, char **argv,
                                       int *i)
{
    const char *arg = argv[*i];
    size_t n = strlen(name);
    if (strncmp(arg, name, n))
        return nullptr;
    if (arg[n] == '=')
        return arg + n + 1;
    if (!arg[n] && *i + 1 < argc)
        return argv[++*i];
    return nullptr;
}

/* Forwarding drivers handle their own help only when it is the entire request. */
static inline bool cmdlib_wants_help(int argc, char **argv)
{
    return argc == 2 && !strcmp(argv[1], "--help");
}

} // namespace common
#endif
