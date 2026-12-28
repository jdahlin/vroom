/*
 * module-interface.cpp: C++20 module units on clang's command line
 * (doc/PLAN-modules.md, MO2): --precompile, -fmodule-output[=FILE].
 *
 * vcc's module file (.pcm) is not clang's format: a header of lines (the
 * options that must match, the module's name, the files it was made from) and
 * the module unit's text after phase 4, which an importing translation unit
 * reads again.  The text is as -E prints it, with its line markers, so that
 * diagnostics and debug information name the files it came from.
 */
module;

#include <array>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

module driver;

import :internal;

extern "C++" {

namespace driver
{

/* where the module file goes: --precompile's -o, -fmodule-output='s value,
   else beside the object, or beside the source without one */
static const char *module_file_name(const Job *job, char *made, size_t cap)
{
    if (job->precompile && job->output_file)
        return job->output_file;
    if (job->module_output_file)
        return job->module_output_file;
    const char *beside = job->main_file;
    if (!job->precompile && job->output_file)
        beside = job->output_file;
    size_t stem = strlen(beside);
    const char *separator = port::path_last_separator(beside);
    const char *dot = strrchr(beside, '.');
    if (dot && (!separator || dot > separator))
        stem = static_cast<size_t>(dot - beside);
    if (snprintf(made, cap, "%.*s.pcm", static_cast<int>(stem), beside) >=
        static_cast<int>(cap))
        return nullptr;
    return made;
}

/* the unit is preprocessed once more, as text: the compile read its tokens */
int module_file_write(const Job *job, const Environment *env)
{
    std::array<char, 4096> made;
    const char *name = module_file_name(job, made.data(), made.size());
    if (!name) {
        dprintf(job->errfd,
                "vcc: error: the name of %s's module file is too "
                "long\n",
                job->main_file);
        return 1;
    }
    pp::Opts options = job->pp_options;
    options.markers = 1;
    /* (its warnings were given when the unit was compiled) */
    static constexpr std::array quiet{"-w"};
    options.wargs = quiet.data();
    options.nwargs = quiet.size();
    pp::Context *p = pp::pp_open(&options);
    if (!p)
        return 1;
    const char *text = nullptr;
    size_t length = 0;
    pp::text_render(p, &text, &length);
    common::Buffer file = {};
    int status = 1;
    if (!pp::error_count(p)) {
        if (cplusplus::module_file_make(
                {.edition = job->cxx, .gnu = !job->strict_standard},
                {text, length}, file))
            status = driver::output_file_write(env->cwd, name, file.p, file.n,
                                               job->errfd);
        else
            dprintf(job->errfd,
                    "%s:1:1: error: missing 'export module' declaration in "
                    "module interface unit\n",
                    job->main_file);
    }
    common::buffer_release(&file);
    pp::pp_close(p);
    return status;
}

} // namespace driver

} // extern "C++"
