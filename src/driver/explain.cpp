/*
 * explain.c: `vcc --explain [ID]`: print a diagnostic's page, or the list of ids.
 *
 * The pages are the Markdown files in doc/diag/, compiled into explain.inc by src/tools/gen-explain.py (`--check` says
 * whether it is current); the table is read only, so any thread can call explain.  driver_job_run tries it
 * first, and -1 means the command line had no --explain and the job goes on.  The id may be given as
 * -fdiagnostics-show-id prints it, `[id]`.  Output goes to env->outfd, an unknown id's error to
 * env->errfd.
 */
#include "driver-internal.h"

namespace driver
{

/* vcc --explain [ID]: the page of a diagnostic id (doc/diag, compiled in), or the
   list of ids; -1 when the command line has no --explain */
static const struct {
    const char *id, *text;
} explain_pages[] = {
#include "explain.inc"
};

VPRIV __attribute__((noinline, cold)) int
explain_run(int argc, char **argv, const driver::Environment *env)
{
    const char *id = nullptr;
    bool any = false;
    int outfd;
    if (env->outfd >= 0) {
        outfd = env->outfd;
    } else {
        outfd = 1;
    }

    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--explain")) {
            any = true;
            if (i + 1 < argc) {
                id = argv[i + 1];
            } else {
                id = nullptr;
            }
        } else if (!strncmp(argv[i], "--explain=", 10)) {
            any = true;
            id = argv[i] + 10;
        }
    if (!any)
        return -1;
    if (id && id[0] == '[') /* as -fdiagnostics-show-id prints it: [id] */
        id++;
    for (size_t i = 0; id && i < sizeof(driver::explain_pages) /
                                     sizeof(driver::explain_pages[0]);
         i++) {
        size_t l = strlen(driver::explain_pages[i].id);

        if (!strncmp(id, driver::explain_pages[i].id, l) &&
            (!id[l] || id[l] == ']')) {
            if (driver::output_write_all(
                    outfd, driver::explain_pages[i].text,
                    strlen(driver::explain_pages[i].text))) {
                return 1;
            } else {
                return 0;
            }
        }
    }
    if (id)
        dprintf(env->errfd >= 0 ? env->errfd : 2,
                "vcc: error: no explanation for '%s' (vcc --explain lists the "
                "ids)\n",
                id);
    else
        for (auto driver_explain_page : driver::explain_pages)
            dprintf(outfd, "%s\n", driver_explain_page.id);
    if (id) {
        return 1;
    } else {
        return 0;
    }
}

} // namespace driver
