/*
 * depfile.c: the make rule of -MD/-MMD/-M/-MM, and the name and target it is written under.
 *
 * driver_depfile_write reproduces clang's DependencyFileGenerator byte for byte (src/scripts/vcc-diff.py deps checks
 * it): names from pp_file_names wrapped at 75 columns, `./` dropped, `<stdin>` left out, -MMD/-MM
 * without system headers, -MP phony targets for every file but the main one.  `first` is a file that
 * comes before the rest (Darwin's SDKSettings.json, which clang reads).  driver_depfile_names sets
 * the target (-MT, -o, or the source's object name) and the file's name (-MF, or the target's with
 * .d) in the job.  The text is built in a job buffer and written with driver_output_file_write/driver_output_write; a failure
 * is reported on the job's error fd and returned as 1.
 */
#include "common/scoped-cleanup.h"
#include "port/path.h"
#include "driver-internal.h"
#include "port/fd.h"

namespace driver
{

/* make-style dependency file, as clang -MD writes it */
/* the make rule, as clang's DependencyFileGenerator: lines wrapped at 75
 * columns, -MMD/-MM without system headers, -MP phony targets.
 * depfile NULL: to -o or stdout (-M/-MM). */
VPRIV int depfile_write(const pp::Context *p, const char *cwd,
                        const char *depfile, const char *target, int nosys,
                        int phony, const char *first, const char *out,
                        int outfd, int errfd)
{
    /* (not kept between jobs: vbuild's job threads end without freeing) */
    common::Owned<common::vector<const char *>> names;
    size_t col = 0;

    pp::file_names(p, &names, nosys);
    size_t n = names.size();
    common::Buffer d = {};
    int r = 0;

    common::buffer_string_append(&d, target);
    common::buffer_string_append(&d, ":");
    col = strlen(target) + 1;
    for (size_t i = first ? static_cast<size_t>(-1) : 0; i + 1 < n + 1;
         i++) { /* first: Darwin's SDKSettings.json */
        const char *f = nullptr;
        if (i == static_cast<size_t>(-1)) {
            f = first;
        } else {
            f = names[i];
        }
        size_t l = 0;

        if (i == 0 && !strcmp(f, "<stdin>"))
            continue; /* clang: a main file from stdin is no dependency */
        while (f[0] == '.' && f[1] == '/') /* clang drops "./" */
            f += 2;
        l = strlen(f);
        if (col + l + 3 > 75) { /* room for a trailing " \\" */
            common::buffer_string_append(&d, " \\\n ");
            col = 2;
        }
        common::buffer_string_append(&d, " ");
        common::buffer_string_append(&d, f);
        col += l + 1;
    }
    common::buffer_string_append(&d, "\n");
    if (phony)
        for (size_t i = first ? static_cast<size_t>(-1) : 1; i + 1 < n + 1;
             i += i == static_cast<size_t>(-1)
                      ? 2
                      : 1) { /* not names[0], the main file */
            const char *f = nullptr;
            if (i == static_cast<size_t>(-1)) {
                f = first;
            } else {
                f = names[i];
            }

            while (f[0] == '.' && f[1] == '/')
                f += 2;
            common::buffer_string_append(&d, f);
            common::buffer_string_append(&d, ":\n");
        }
    if (depfile) {
        r = driver::output_file_write(cwd, depfile, d.p, d.n, errfd);
    } else {
        r = driver::output_write(cwd, out, outfd, d.p, d.n, errfd);
    }
    common::buffer_release(&d);
    return r;
}

void depfile_target_add(char *targets, size_t size, const char *target,
                        bool quoted)
{
    size_t k = strlen(targets);
    if (k && k + 1 < size)
        targets[k++] = ' ';
    for (const char *t = target; *t && k + 3 < size; t++) {
        if (quoted && *t == '$')
            targets[k++] = '$';
        else if (quoted && (*t == ' ' || *t == '\t' || *t == '#'))
            targets[k++] = '\\';
        targets[k++] = *t;
    }
    targets[k] = 0;
}

/* the dependency file's target and name */
VPRIV void depfile_names(driver::Job *job)
{
    /* dependency rules, as clang: the target is -o (not for -M/-MM) or the
	   source's basename with .o; -MD's file is the target's with .d */
    job->depfile_target = job->dependency_target;
    if (job->dependency_print_mode) {
        job->depfile_omit_system =
            static_cast<int>(job->dependency_print_mode == 2);
    } else {
        job->depfile_omit_system =
            static_cast<int>(job->dependency_file_mode == 2);
    }
    job->depfile_first_input = nullptr;

    if (!job->depfile_target) {
        if (job->output_file && strcmp(job->output_file, "-") &&
            !job->dependency_print_mode) {
            job->depfile_target = job->output_file;
        } else {
            job->depfile_target = driver::object_name(
                job->main_file, job->dependency_target_buffer,
                sizeof(job->dependency_target_buffer));
        }
    }
    if (job->dependency_file_mode && !job->dependency_print_mode &&
        !job->depfile) {
        const char *st = nullptr;
        if (job->output_file && strcmp(job->output_file, "-")) {
            st = job->output_file;
        } else {
            st = driver::object_name(
                job->main_file, job->dependency_target_buffer + 2048, 2048);
        }
        const char *sl = port::path_last_separator(st), *dot = strrchr(st, '.');

        if (dot && sl && dot < sl)
            dot = nullptr;
        int selected = 0;
        if (dot) {
            selected = static_cast<int>(dot - st);
        } else {
            selected = static_cast<int>(static_cast<long>(strlen(st)));
        }
        snprintf(job->depfile_name_buffer, sizeof(job->depfile_name_buffer),
                 "%.*s.d", selected, st);
        job->depfile = job->depfile_name_buffer;
    }
}

} // namespace driver
