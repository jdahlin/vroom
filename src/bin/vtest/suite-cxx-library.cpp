/*
 * The cxx-library suite: vroom's own C++ standard library, src/headers/cxx (doc/PLAN-std-library.md).
 *
 * Each program of src/test/cxx-library is built with `v++ -stdlib=vroom` and run, in every edition from C++17 on.
 * It checks itself and ends with status 0.  A program with a `// since 20` line starts at that edition, and the
 * compiler refuses one with `// refused TEXT` lines and says each TEXT,
 * and none that is in a `// unsaid TEXT` line.
 */
#include "check.h"
#include "collector.h"
#include "port/process.h"
#include "port/tree.h"
#include <array>
#include <host/posix.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

struct LibraryProgram {
    char *source = nullptr;
    char *image = nullptr;
    char *standard = nullptr;
    /* what it is refused with; empty: it builds and runs */
    common::vector<char *> refusals;
    common::vector<char *> unsaid;
};

struct Library {
    char *programs = nullptr;
    Options options;
    common::vector<LibraryProgram> cases;
};

Library library;

/* what is behind `mark`, to the end of each line that has it */
common::vector<char *> lines_after(const char *text, const char *mark)
{
    common::vector<char *> lines;
    for (const char *line = strstr(text, mark); line;
         line = strstr(line, mark)) {
        line += strlen(mark);
        lines.push_back(
            text_format("%.*s", static_cast<int>(strcspn(line, "\n")), line));
    }
    return lines;
}

char *judge(void *, const Instance &instance)
{
    const LibraryProgram &program = library.cases[instance.index];
    std::array<char *, 7> words = {
        program.standard,
        text_dup("-stdlib=vroom"),
        text_dup(library.options.level),
        program.source,
        text_dup("-o"),
        program.image,
        text_dup("-lpthread"),
    };
    char *messages = nullptr;
    const int status = compile_capture(library.programs, words.data(),
                                       static_cast<int>(words.size()),
                                       &messages, nullptr, "v++");
    const char *said = messages ? messages : "";
    if (program.refusals.empty() && status)
        return text_format("build: %s", said);
    if (!program.refusals.empty()) {
        if (!status)
            return text_dup("build: it is not refused");
        for (const char *refusal : program.refusals)
            if (!strstr(said, refusal))
                return text_format("build: it does not say \"%s\": %s", refusal,
                                   said);
        for (const char *text : program.unsaid)
            if (strstr(said, text))
                return text_format("build: it says \"%s\": %s", text, said);
        return nullptr;
    }

    char *log = text_format("%s.log", program.image);
    const int fd = port::file_create(log);
    std::array<char *, 2> command = {program.image, nullptr};
    port::ChildProcess child;
    port::ChildExit end;
    const bool started = port::process_start(
        program.image, command.data(), &child, library.programs, -1, fd, fd);
    port::file_close(fd);
    if (!started)
        return text_dup("run: it did not start");
    if (!port::process_wait(&child, library.options.timeout_milliseconds,
                            &end)) {
        port::process_kill(&child);
        port::process_wait(&child, -1, &end);
        return text_dup("run: it did not end");
    }
    if (end.signal || end.code)
        return text_format("run: status %d, signal %d: %s", end.code,
                           end.signal, file_text(log, nullptr));
    return nullptr;
}

int run_cxx_library(const Host &h, const Options &o)
{
    Collector collector;
    if (strcmp(h.os, "linux") != 0 || h.qemu) {
        collector.drop("cxx-library: for Linux on its own CPU so far");
        return collector_run("cxx-library", collector, judge, nullptr, o, true);
    }
    library.options = o;
    library.programs = text_format("%s/src/test/cxx-library", h.source_root);
    const char *out = o.out_directory;
    if (!out)
        out = text_format("%s/build", h.source_root);
    char *scratch = text_format("%s/cxx-library", out);
    if (!port::tree_make(scratch)) {
        fprintf(stderr, "cxx-library: cannot make %s\n", scratch);
        return 2;
    }
    const std::array<const char *, 1> suffixes = {".cpp"};
    common::vector<char *> files;
    files_below(library.programs, suffixes.data(), suffixes.size(), &files);
    for (const char *file : files) {
        char *source = text_format("%s/%s", library.programs, file);
        const char *text = file_text(source, nullptr);
        if (!text) {
            fprintf(stderr, "cxx-library: cannot read %s\n", source);
            return 2;
        }
        int since = 17;
        if (const char *line = strstr(text, "// since "))
            since = atoi(line + strlen("// since "));
        for (const int edition : {17, 20, 23, 26}) {
            if (edition < since)
                continue;
            collector.test(text_format("%s c++%d", file, edition));
            library.cases.push_back(
                {.source = source,
                 .image = text_format("%s/%s-%d", scratch, file, edition),
                 .standard = text_format("-std=c++%d", edition),
                 .refusals = lines_after(text, "// refused "),
                 .unsaid = lines_after(text, "// unsaid ")});
        }
    }
    return collector_run("cxx-library", collector, judge, nullptr, o, true);
}

Suite cxx_library_suite = {
    .name = "cxx-library",
    .covers = "src/test/cxx-library src/headers/cxx",
    .about = "vroom's own C++ standard library: programs that check "
             "themselves, in every edition (src/test/cxx-library)",
    .run = run_cxx_library};
SuiteRegistration cxx_library_registration(&cxx_library_suite);

} // namespace

} // namespace vtest_suite
