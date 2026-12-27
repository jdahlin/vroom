/*
 * vtest's command line, as pytest's: `vtest [OPTIONS] [SUITE[::TEXT]...]`.
 *
 *   vtest                          every suite this host can run
 *   vtest NAME [NAME...]           those suites;  NAME::TEXT is NAME -k TEXT
 *   vtest NAME --collect-only      list a suite's cases (--co)
 *   vtest --check NAME | --gen NAME | --snapshot NAME | --msvc-run MODE
 *                                  the source checks, generators, snapshots
 *   vtest --show ID | --rerun ID | --report ID | --prune | --run NAME | --list-runs
 *                                  the run archive and named runs
 *
 * There are no subcommands.  cli_translate turns this into the argument vector the tool's parts
 * read; the processes vtest starts itself (a suite's `build`, `run` and `collect`, the image
 * runner) are reached by `--internal WORD ...`, which it passes on unchanged.
 */
#ifndef VTEST_CLI_H
#define VTEST_CLI_H

namespace vtest_suite
{

/* the vector for the parts (its [1] is the part), or null with the reason printed and `exit_code` set */
char **cli_translate(int argc, char **argv, int *new_argc, int *exit_code);

} // namespace vtest_suite

#endif
