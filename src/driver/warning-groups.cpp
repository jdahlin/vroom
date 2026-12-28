/*
 * warning-groups.c: make `-Werror=unknown-warning-option` work: a -W option that names no clang
 * warning group fails the job, as with clang.
 *
 * kbuild's cc-option probes depend on this: a gcc-only flag must fail the probe.  The list of groups
 * is driver/warning-group-names.h, taken from clang's `diagtool tree` (the
 * only place it lives; nothing runs clang at build time).  Only when -Werror=unknown-warning-option
 * is given are the -W options checked; -Wno-X and -Werror=X are checked by X, and only
 * frame-larger-than, larger-than and format take a value (`-Wfoo=5` is unknown).  The job ends with
 * status 1 and clang's message on its error fd.
 */
module;

#include <array>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "warning-group-names.h"

module driver;

import :internal;

extern "C++" {

namespace driver
{

/* 0 to go on; 1: the job ends (status and message set) */
int warning_groups_check(driver::Job *job)
{
    if (job->warning_argument_count) {
        /* clang: a -W option naming no warning group is -Wunknown-warning-option, which kbuild's
		   cc-option probes make an error: gcc-only flags must fail as with clang */
        bool strict = false;

        for (const auto *warning_argument :
             common::vspan(job->warning_arguments, job->warning_argument_count))
            if (!strcmp(warning_argument, "-Werror=unknown-warning-option"))
                strict = true;
        for (int i = 0; strict && i < job->warning_argument_count; i++) {
            const char *w = job->warning_arguments[i] + 2;
            std::array<char, 128> name;
            size_t n = 0;
            bool found = false;

            if (job->warning_arguments[i][1] != 'W' || !strcmp(w, "error") ||
                !strcmp(w, "all") || !strcmp(w, "extra") ||
                !strcmp(w, "everything"))
                continue;
            if (!strncmp(w, "no-", 3))
                w += 3;
            if (!strcmp(w, "error") || !strcmp(w, "everything"))
                continue; /* (-Wno-error) */
            if (!strncmp(w, "error=", 6))
                w += 6;
            n = strcspn(w, "=");
            if (!n || n >= sizeof name)
                continue;
            memcpy(name.data(), w, n);
            name[n] = 0;
            for (size_t k = 0; k < driver::warning_group_names.size() && !found;
                 k++)
                found = !strcmp(driver::warning_group_names[k], name.data());
            if (found && w[n] == '=' &&
                strcmp(name.data(), "frame-larger-than") &&
                strcmp(name.data(), "larger-than") &&
                strcmp(name.data(), "format"))
                found =
                    false; /* (clang takes a value for these only: -Wimplicit-fallthrough=5 is unknown) */
            if (!found) {
                dprintf(job->errfd,
                        "error: unknown warning option '%s' "
                        "[-Werror,-Wunknown-warning-option]\n",
                        job->warning_arguments[i]);
                job->status = 1;
                return 1;
            }
        }
    }
    return 0;
}

} // namespace driver

} // extern "C++"
