/* Named runs: the registry, the resolved plan (--explain) and the supervisor (named-run.h). */
#include "named-run.h"
#include "suite.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <host/process.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace vtest_suite
{

namespace
{

NamedRun *first_run;

struct Plan {
    const NamedRun *run = nullptr;
    int jobs = 0;
    const char *level =
        nullptr; /* -O L: the level of every step that does not pin its own */
    const char *record = nullptr;
};

bool step_pins_level(const RunStep &step)
{
    bool pinned = false;
    for (const char *a : step.arguments)
        if (a && !strcmp(a, "-O"))
            pinned = true;
    return pinned;
}

/* the command of a step as an argument vector (the first element is this tool) */
common::vector<char *> step_command(const Plan &plan, const RunStep &step,
                                    size_t index, const char *self)
{
    common::vector<char *> v;
    v.push_back(text_dup(self));
    v.push_back(text_dup("--internal"));
    v.push_back(text_dup("suite"));
    v.push_back(text_dup(step.suite));
    for (const char *a : step.arguments)
        if (a)
            v.push_back(text_dup(a));
    if (plan.level && !step_pins_level(step)) {
        v.push_back(text_dup("-O"));
        v.push_back(text_dup(plan.level));
    }
    if (plan.jobs > 0) {
        v.push_back(text_dup("-j"));
        v.push_back(text_format("%d", plan.jobs));
    }
    if (plan.record) {
        v.push_back(text_dup("--record"));
        v.push_back(
            text_format("%s/%02zu-%s", plan.record, index + 1, step.name));
    }
    v.push_back(nullptr);
    return v;
}

bool managed(const char *entry)
{
    bool found = false;
    for (const char *name : managed_environment) {
        size_t n = strlen(name);
        if (!strncmp(entry, name, n) && entry[n] == '=')
            found = true;
    }
    return found;
}

/* the step's environment: the parent's, the managed names removed, then the step's values */
common::vector<char *> step_environment(const RunStep &step)
{
    common::vector<char *> env;
#ifndef _WIN32
    for (char **e = environ; e && *e; e++)
        if (!managed(*e))
            env.push_back(*e);
#endif
    for (const EnvSetting &s : step.environment)
        if (s.name)
            env.push_back(text_format("%s=%s", s.name, s.value));
    env.push_back(nullptr);
    return env;
}

void usage()
{
    fprintf(stderr,
            "usage: vtest --run NAME [-j N] [-O L] [--record DIR] [--explain]\n"
            "       vtest --list-runs [--all]\n");
}

int explain(const Plan &plan, const char *self)
{
    printf("run %s: %s\n", plan.run->name, plan.run->about);
    for (size_t i = 0; i < plan.run->step_count; i++) {
        const RunStep &step = plan.run->steps[i];
        printf("  step %zu %s: suite %s\n", i + 1, step.name, step.suite);
        common::vector<char *> v = step_command(plan, step, i, self);
        printf("    command:");
        for (int k = 0; k < std::ssize(v) && v[k]; k++)
            printf(" %s", v[k]);
        printf("\n    removed from the environment:");
        for (const char *name : managed_environment)
            printf(" %s", name);
        printf("\n    set:");
        bool any = false;
        for (const EnvSetting &s : step.environment)
            if (s.name) {
                printf(" %s=%s", s.name, s.value);
                any = true;
            }
        if (!any)
            printf(" (nothing)");
        printf("\n");
    }
    return 0;
}

#ifndef _WIN32
int run_step(const Plan &plan, const RunStep &step, size_t index,
             const char *self)
{
    common::vector<char *> command = step_command(plan, step, index, self);
    common::vector<char *> env = step_environment(step);
    fflush(nullptr);
    pid_t child = fork();
    if (child < 0)
        return 127;
    if (child == 0) {
        execve(self, command.data(), env.data());
        _exit(127);
    }
    int status = 0;
    while (waitpid(child, &status, 0) != child)
        ;
    if (WIFEXITED(status))
        return WEXITSTATUS(status);
    return 128 + WTERMSIG(status);
}
#endif

} // namespace

NamedRunRegistration::NamedRunRegistration(NamedRun *run)
{
    run->next = first_run;
    first_run = run;
}

NamedRun *named_run_first()
{
    return first_run;
}

int named_run_main(int argc, char **argv)
{
    const char *name = nullptr;
    bool want_explain = false, list = false, all = false;
    Plan plan;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--run") && i + 1 < argc)
            name = argv[++i];
        else if (!strcmp(argv[i], "--list-runs"))
            list = true;
        else if (!strcmp(argv[i], "--all"))
            all = true;
        else if (!strcmp(argv[i], "--explain"))
            want_explain = true;
        else if (!strcmp(argv[i], "-j") && i + 1 < argc)
            plan.jobs = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-O") && i + 1 < argc) {
            plan.level = argv[++i];
        } else if (!strcmp(argv[i], "--record") && i + 1 < argc)
            plan.record = argv[++i];
        else {
            fprintf(stderr, "vtest: unknown option %s of --run\n", argv[i]);
            usage();
            return 2;
        }
    }
    if (list) {
        for (const NamedRun *r = first_run; r; r = r->next)
            if (all || !r->probe)
                printf("%-18s %zu steps  %s\n", r->name, r->step_count,
                       r->about);
        return 0;
    }
    if (!name) {
        usage();
        return 2;
    }
    for (const NamedRun *r = first_run; r; r = r->next)
        if (!strcmp(r->name, name))
            plan.run = r;
    if (!plan.run) {
        fprintf(stderr, "vtest: no run named %s (--list-runs)\n", name);
        return 2;
    }
    char *self = realpath("/proc/self/exe", nullptr);
    if (!self)
        self = argv[0];
    /* every step names a registered suite: refused before the first starts */
    for (size_t i = 0; i < plan.run->step_count; i++) {
        bool known = false;
        for (const Suite *s = suite_first(); s; s = s->next)
            known |= !strcmp(s->name, plan.run->steps[i].suite);
        if (!known) {
            fprintf(stderr, "vtest: run %s step %s: no suite %s\n",
                    plan.run->name, plan.run->steps[i].name,
                    plan.run->steps[i].suite);
            return 2;
        }
    }
    if (want_explain)
        return explain(plan, self);
#ifdef _WIN32
    fprintf(stderr, "vtest: --run is not available on this host\n");
    return 2;
#else
    int failed_steps = 0;
    for (size_t i = 0; i < plan.run->step_count; i++) {
        const RunStep &step = plan.run->steps[i];
        printf("== run %s, step %zu/%zu %s (suite %s)\n", plan.run->name, i + 1,
               plan.run->step_count, step.name, step.suite);
        int code = run_step(plan, step, i, self);
        if (code) {
            printf("== step %s ended with %d\n", step.name, code);
            failed_steps++;
        }
    }
    printf("== run %s: %zu steps, %d failed\n", plan.run->name,
           plan.run->step_count, failed_steps);
    if (failed_steps)
        return 1;
    return 0;
#endif
}

} // namespace vtest_suite
