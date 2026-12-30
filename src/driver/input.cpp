/*
 * input.c: read the main file whole into memory when it is `-`, a device or a pipe.
 *
 * Regular files are mapped by the preprocessor itself; this covers what cannot be (stdin, kbuild's
 * probes that compile /dev/null).  The lexer wants one padded piece, so the input is read to the end
 * into a per-thread buffer that is reused by the next job on the thread (the result points into it:
 * valid until the thread's next driver_input_stdin_read).  The input is read from env->infd.  Fails the job (status 1, message on
 * the job's error fd) on a read error or input of 2 GB or more; assembler input from stdin is a usage
 * error (status 2).
 */
module;

#include <algorithm>
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "common/attributes.h"

module driver;

import :internal;

extern "C++" {

namespace driver
{

/* the input `-`, whole (the lexer wants it padded in one piece); nonzero after an error (reported) */
static VNOINLINE VCOLD int input_stdin_read(int fd, int errfd, const char **src,
                                            size_t *len)
{
    static thread_local common::vector<char> ib;
    size_t n = 0;

    for (;;) {
        ptrdiff_t k = 0;

        ib.reserve(std::max(n + 65536, size_t{1} << 20));
        k = port::file_read_bytes(fd, ib.data() + n, ib.capacity() - n);
        if (k < 0 && errno == EINTR)
            continue;
        if (k < 0) {
            dprintf(errfd, "vcc: error: cannot read stdin: %s\n",
                    strerror(errno));
            return 1;
        }
        if (k == 0)
            break;
        n += static_cast<size_t>(k);
        if (n >= (1u << 31)) {
            dprintf(errfd,
                    "vcc: error: <stdin>: file too large (2 GB or more)\n");
            return 1;
        }
    }
    *src = ib.data(), *len = n;
    return 0;
}

/* the unit in the module file (module-file.h) is the input, analysed by the
   standard it was written with, whatever -std says ([impl.clang]) */
static bool module_file_unpack(driver::Job *job)
{
    auto file = cplusplus::module_file_read({job->stdin_src, job->stdin_len});
    if (!file) {
        dprintf(job->errfd, "vcc: error: %s: not a module file of vcc's\n",
                job->main_file);
        return false;
    }
    job->stdin_src = file->text.data();
    job->stdin_len = file->text.size();
    job->cxx = file->options.edition;
    job->pp_options.cxx = job->cxx;
    job->strict_standard = static_cast<int>(!file->options.gnu);
    return true;
}

/* 0 to go on; 1: the job ends (status and message set) */
int input_read(driver::Job *job, const driver::Environment *env)
{
    if (!strcmp(job->main_file, "-") && job->raw_assembler == 1) {
        dprintf(job->errfd,
                "vcc: error: assembler input from stdin is not supported\n");
        job->status = 2;
        return 1;
    }
    if (!strcmp(job->main_file, "-")) {
        if (driver::input_stdin_read(env->infd, job->errfd, &job->stdin_src,
                                     &job->stdin_len)) {
            job->status = 1;
            return 1;
        }
    } else {
        /* a device or pipe (kbuild's probes compile /dev/null): read whole, as stdin */
        port::FileStat dst{};

        if (!port::path_stat(job->main_file, &dst) &&
            (job->module_file_input || !port::mode_is_regular(dst.st_mode)) &&
            !port::mode_is_directory(dst.st_mode)) {
            int dfd = port::file_open_read(job->main_file);

            if (dfd < 0 ||
                driver::input_stdin_read(dfd, job->errfd, &job->stdin_src,
                                         &job->stdin_len)) {
                if (dfd >= 0)
                    port::file_close(dfd);
                dprintf(job->errfd, "vcc: error: %s: cannot read\n",
                        job->main_file);
                job->status = 1;
                return 1;
            }
            port::file_close(dfd);
            if (job->module_file_input && !module_file_unpack(job)) {
                job->status = 1;
                return 1;
            }
        }
    }
    return 0;
}

} // namespace driver

} // extern "C++"
