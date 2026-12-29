/*
 * link-time.cpp: -flto (doc/PLAN-lto.md).  A unit's object has the words of the command line that made it, and the
 * link runs that job again with the unit in place of the source: every option means what it meant.
 */
#include <string_view>

#include "driver-internal.h"
#include "codegen/emit.h"
#include "codegen/link-unit.h"
#include "driver/link-time.h"
#include "port/fd.h"
#include "port/task.h"

namespace driver
{
namespace
{

/* what only says where the job's files go: the same source gives the same object under any names of those */
bool names_output(std::string_view word, bool *takes_next)
{
    for (std::string_view option : {"-MF", "-MT", "-MQ", "-MJ", "-o"})
        if (word.starts_with(option)) {
            *takes_next = word == option;
            return true;
        }
    *takes_next = false;
    return word == "-MD" || word == "-MMD" || word == "-MP" || word == "-MG";
}

struct UnitJobs {
    ld::LinkUnit *units;
    int errfd;
    std::atomic<bool> failed;
};

void unit_compile(void *arg, size_t i)
{
    auto *jobs = static_cast<UnitJobs *>(arg);
    ld::LinkUnit &input = jobs->units[i];
    codegen::LinkUnit unit;
    if (const char *wrong = unit.open(
            static_cast<const char *>(static_cast<const void *>(input.bytes)),
            input.size)) {
        dprintf(jobs->errfd, "vcc: error: %s: %s\n", input.path, wrong);
        jobs->failed = true;
        unit.close();
        return;
    }
    /* the directory, then the arguments */
    common::vector<char *> words{};
    std::string_view left = unit.command();
    while (!left.empty()) {
        const size_t length = left.find('\0');
        words.push_back(const_cast<char *>(left.data()));
        left.remove_prefix(length + 1);
    }
    const int count = static_cast<int>(words.size()) - 1;
    words.push_back(nullptr);
    LinkTimeJob job = {.unit = &unit, .path = input.path};
    Environment environment = {.outfd = 1, .errfd = jobs->errfd};
    if (*words[0])
        environment.cwd = words[0];
    environment.link_time = &job;
    if (job_run(count, words.data() + 1, &environment) || !job.object) {
        dprintf(jobs->errfd, "vcc: error: %s: cannot compile the unit\n",
                input.path);
        jobs->failed = true;
    }
    input.object = job.object;
    input.object_size = job.object_size;
    words.release();
    unit.close();
}

} // namespace

VPRIV void link_command_make(const Job *job, const Environment *env,
                             common::Buffer *out)
{
    /* (nothing else in the object depends on where it was compiled) */
    if (job->debug && env->cwd)
        common::buffer_string_append(out, env->cwd);
    else if (job->debug) {
        std::array<char, 4096> here;
        common::buffer_string_append(
            out, port::path_current_directory(here.data(), here.size()));
    }
    common::buffer_append(out, "", 1);
    for (int i = 0; i < job->pp_options.argc; i++) {
        const char *word = job->pp_options.argv[i];
        bool takes_next = false;
        if (!i)
            word = "v++"; /* (as named by who ran it) */
        else if (names_output(word, &takes_next)) {
            i += takes_next;
            continue;
        }
        common::buffer_append(out, word, strlen(word) + 1);
    }
}

VPRIV void link_time_job_set(Job *job)
{
    job->stdin_src = "";
    job->stdin_len = 0;
    job->depfile = nullptr;
    job->dependency_file_mode = 0;
    job->dependency_print_mode = 0;
    job->pch_path = nullptr;
    job->pch_ignore = 1;
    job->include_text.n = 0;
    job->include_macros_text.n = 0;
}

VPRIV int job_compile_link_unit(const Job *job, pp::Context *p,
                                const Environment *env, const cc::Options *co)
{
    cc::Unit *unit = nullptr;
    int failed = 1;
    if (const char *wrong = env->link_time->unit->read(p, co, &unit))
        dprintf(job->errfd, "vcc: error: %s: %s\n", env->link_time->path,
                wrong);
    else
        failed = codegen::codegen_built_unit_emit(unit) != 0;
    codegen::codegen_built_unit_close(unit);
    return failed;
}

bool link_units_compile(ld::LinkUnit *units, uint32_t count, FILE *err)
{
    fflush(err);
    UnitJobs jobs = {.units = units, .errfd = fileno(err), .failed = false};
    if (jobs.errfd < 0)
        jobs.errfd = 2;
    port::task_parallel_for(count, 0, unit_compile, &jobs, 0);
    return !jobs.failed;
}

} // namespace driver
