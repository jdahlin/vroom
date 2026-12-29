/*
 * module-scan.cpp: which C++20 modules a source provides and needs, for the
 * build system (doc/PLAN-modules.md, MO5): phase 4 alone, its answer written
 * as WG21 P1689's JSON.  The command line and the output are those of
 *
 *     clang-scan-deps -format=p1689 -- COMPILER ARGUMENTS
 *
 * so that CMAKE_CXX_COMPILER_CLANG_SCAN_DEPS can name v++.
 */
module;

#include <array>
#include <stddef.h>
#include <stdio.h>
#include <string_view>

module driver;

import :internal;

extern "C++" {

namespace driver
{

static void append(common::Buffer &out, std::string_view text)
{
    common::buffer_append(&out, text.data(), text.size());
}

static void append_string(common::Buffer &out, std::string_view text)
{
    append(out, "\"");
    for (char c : text) {
        if (c == '"' || c == '\\') {
            append(out, "\\");
        } else if (static_cast<unsigned char>(c) < 0x20) {
            std::array<char, 8> escape;
            snprintf(escape.data(), escape.size(), "\\u%04x", c);
            append(out, escape.data());
            continue;
        }
        append(out, {&c, 1});
    }
    append(out, "\"");
}

/* whether one of the lines is `line` */
static bool has_line(const common::Buffer &lines, std::string_view line)
{
    std::string_view rest{lines.p, lines.n};
    while (!rest.empty()) {
        size_t length = rest.find('\n');
        if (rest.substr(0, length) == line)
            return true;
        rest.remove_prefix(length + 1);
    }
    return false;
}

static void require(common::Buffer &required, std::string_view name)
{
    if (has_line(required, name))
        return;
    append(required, name);
    append(required, "\n");
}

int module_scan_write(const Job *job, const Environment *env,
                      std::string_view text)
{
    common::Buffer module = {};   /* the unit's own, with its partition */
    common::Buffer required = {}; /* a name a line */
    common::Buffer name = {};
    bool exported = false;
    cplusplus::ModuleLine line{};
    while (cplusplus::module_line_next(text, line, name)) {
        std::string_view named{name.p, name.n};
        if (line.kind == cplusplus::ModuleLineKind::Module) {
            append(module, named);
            exported = line.exported;
            continue;
        }
        if (!named.starts_with(':')) {
            require(required, named);
            continue;
        }
        /* [module.import]/3: a partition of the unit's own module */
        std::string_view own{module.p, module.n};
        common::Buffer whole = {};
        append(whole, own.substr(0, own.find(':')));
        append(whole, named);
        require(required, {whole.p, whole.n});
        common::buffer_release(&whole);
    }
    std::string_view own{module.p, module.n};
    bool provides = exported || own.contains(':');
    /* [module.unit]/8: an implementation unit imports its interface */
    if (!own.empty() && !provides)
        require(required, own);

    common::Buffer out = {};
    append(out, "{\n  \"revision\": 0,\n  \"rules\": [\n    {\n"
                "      \"primary-output\": ");
    std::string_view primary;
    if (job->output_file)
        primary = job->output_file;
    append_string(out, primary);
    if (provides) {
        append(out, ",\n      \"provides\": [\n        {\n"
                    "          \"is-interface\": ");
        if (exported)
            append(out, "true");
        else
            append(out, "false");
        append(out, ",\n          \"logical-name\": ");
        append_string(out, own);
        append(out, ",\n          \"source-path\": ");
        append_string(out, job->main_file);
        append(out, "\n        }\n      ]");
    }
    std::string_view rest{required.p, required.n};
    std::string_view before = ",\n      \"requires\": [\n";
    while (!rest.empty()) {
        size_t length = rest.find('\n');
        append(out, before);
        append(out, "        {\n          \"logical-name\": ");
        append_string(out, rest.substr(0, length));
        append(out, "\n        }");
        before = ",\n";
        rest.remove_prefix(length + 1);
    }
    if (required.n)
        append(out, "\n      ]");
    append(out, "\n    }\n  ],\n  \"version\": 1\n}\n");
    int status = driver::output_write(env->cwd, nullptr, env->outfd, out.p,
                                      out.n, job->errfd);
    common::buffer_release(&out);
    common::buffer_release(&name);
    common::buffer_release(&required);
    common::buffer_release(&module);
    return status;
}

/* `v++ -format=p1689 -- COMPILER ARGUMENTS`: 0, or where the compiler's
   command line begins */
int module_scan_command(int argc, char **argv)
{
    bool scan = false;
    for (int i = 1; i < argc; i++) {
        std::string_view argument = argv[i];
        if (argument == "--") {
            if (scan && i + 1 < argc)
                return i + 1;
            return 0;
        }
        if (argument != "-format=p1689")
            return 0;
        scan = true;
    }
    return 0;
}

} // namespace driver

} // extern "C++"
