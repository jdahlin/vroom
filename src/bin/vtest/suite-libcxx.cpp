/*
 * The libcxx suite: libc++'s tests of the standard (src/test/libcxx, imported from LLVM) on vroom's own C++ library.
 *
 * Each test is built with `v++ -stdlib=vroom` in C++17 and in C++20, as far as it is for that edition, and run.
 * A file says itself what it needs, in the words of LLVM's lit:
 *
 *   // UNSUPPORTED: c++03, c++11 && !linux      not run where one of these holds; XFAIL the same
 *   // REQUIRES: std-at-least-c++20             run only where all of these hold
 *   // ADDITIONAL_COMPILE_FLAGS: -DX            and with (has-fconstexpr-steps) behind the word
 *   // FILE_DEPENDENCIES: test.dat              the files it reads: it runs in a directory that has them
 *
 * NAME.compile.pass.cpp is only compiled, and NAME.compile.fail.cpp is not to compile.  A test that fails has a
 * directive of ours in its first line, `//% xfail bug=#123`, with `when=std:20` when it fails in that edition only.
 *
 * The programs are for an ordinary user: no limit on threads and no file's mode holds for root, which a container's
 * jobs are, so root runs them as `nobody`.
 */
#include "check.h"
#include "collector.h"
#include "directive.h"
#include "port/file.h"
#include "port/process.h"
#include "port/tree.h"
#include <algorithm>
#include <array>
#include <ctype.h>
#include <host/posix.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>

namespace vtest_suite
{

namespace
{

constexpr std::array<const char *, 2> Editions = {"17", "20"};

/* what holds here, beside the edition */
constexpr std::array<std::string_view, 9> Features = {
    "linux",
    "stdlib=vroom",
    "has-64-bit-atomics",
    "has-1024-bit-atomics",
    "can-create-symlinks",
    "long_tests",
    "optimization=none",
    "has-no-zdump",
    "target=x86_64-unknown-linux-gnu"};

/* (substr can throw, and the C++ library is not linked) */
std::string_view part_of(std::string_view text, size_t from,
                         size_t count = std::string_view::npos)
{
    from = std::min(from, text.size());
    return {text.data() + from, std::min(count, text.size() - from)};
}

/* a boolean expression of features: names, `!`, `&&`, `||` and parentheses; {{REGEX}} in a name matches any text */
class Condition
{
    std::string_view text_;
    int edition_;
    bool has_english_;

    void blanks()
    {
        while (!text_.empty() && text_.front() == ' ')
            text_.remove_prefix(1);
    }
    bool take(std::string_view word)
    {
        blanks();
        if (!text_.starts_with(word))
            return false;
        text_.remove_prefix(word.size());
        return true;
    }
    /* whether NAME, which may have a {{.*}} or {{.+}}, is the feature */
    static bool matches(std::string_view name, std::string_view feature)
    {
        const size_t open = name.find("{{");
        if (open == name.npos)
            return name == feature;
        const size_t close = name.find("}}", open);
        const std::string_view behind = part_of(name, close + 2);
        if (!feature.starts_with(part_of(name, 0, open)))
            return false;
        feature.remove_prefix(open);
        for (; !feature.empty(); feature.remove_prefix(1))
            if (matches(behind, feature))
                return true;
        return matches(behind, feature);
    }
    bool holds(std::string_view name) const
    {
        constexpr std::string_view AtLeast = "std-at-least-c++";
        const bool at_least = name.starts_with(AtLeast);
        if (at_least || name.starts_with("c++")) {
            name.remove_prefix(at_least ? AtLeast.size() : 3);
            if (name.empty() || !isdigit(name.front()))
                return false;
            const int edition = atoi(name.data());
            return at_least ? edition == 3 || edition <= edition_
                            : edition == edition_;
        }
        if (name == "locale.en_US.UTF-8")
            return has_english_;
        for (const std::string_view feature : Features)
            if (matches(name, feature))
                return true;
        return false;
    }
    bool primary()
    {
        if (take("!"))
            return !primary();
        if (take("(")) {
            const bool value = either();
            take(")");
            return value;
        }
        blanks();
        size_t n = 0;
        while (n < text_.size()) {
            if (part_of(text_, n).starts_with("{{"))
                n = text_.find("}}", n) + 2;
            else if (strchr(" ()&|", text_[n]))
                break;
            else
                n++;
        }
        const std::string_view name = part_of(text_, 0, n);
        text_.remove_prefix(n);
        return holds(name);
    }
    bool both()
    {
        bool value = primary();
        while (take("&&"))
            value &= primary();
        return value;
    }
    bool either()
    {
        bool value = both();
        while (take("||"))
            value |= both();
        return value;
    }

  public:
    Condition(std::string_view text, int edition, bool has_english)
        : text_(text), edition_(edition), has_english_(has_english)
    {
    }
    bool value()
    {
        return either();
    }
};

/* the next line `// KEY: TEXT` of a file from *AT on: TEXT; null: there is none */
bool next_rule(const char **at, const char *key, std::string_view *text)
{
    const size_t length = strlen(key);
    while (const char *found = strstr(*at, key)) {
        *at = found + length;
        const char *line = found;
        while (line[-1] == ' ')
            line--;
        if (line[-1] != '/' || line[-2] != '/' || found[length] != ':')
            continue;
        const char *start = found + length + 1;
        *text = {start, strcspn(start, "\r\n")};
        return true;
    }
    return false;
}

/* takes the first part of a list with commas, without the blanks around it */
std::string_view take_part(std::string_view *list)
{
    const size_t comma = list->find(',');
    std::string_view part = part_of(*list, 0, comma);
    list->remove_prefix(comma == list->npos ? list->size() : comma + 1);
    while (!part.empty() && part.front() == ' ')
        part.remove_prefix(1);
    while (!part.empty() && part.back() == ' ')
        part.remove_suffix(1);
    return part;
}

struct LibcxxTest {
    char *source = nullptr;
    char *directory = nullptr; /* the source's */
    const char *edition = nullptr;
    char *known = nullptr; /* the issue, of one that fails */
};

struct LibcxxRun {
    char *support = nullptr;
    char *scratch = nullptr;
    Options options;
    bool has_english = false;
    common::vector<LibcxxTest> tests;
} suite;

bool is_for(const char *text, int edition)
{
    std::string_view list;
    for (const char *key : {"UNSUPPORTED", "XFAIL"})
        for (const char *at = text; next_rule(&at, key, &list);)
            while (!list.empty()) {
                const std::string_view part = take_part(&list);
                if (part == "*" ||
                    Condition(part, edition, suite.has_english).value())
                    return false;
            }
    for (const char *at = text; next_rule(&at, "REQUIRES", &list);)
        while (!list.empty())
            if (!Condition(take_part(&list), edition, suite.has_english)
                     .value())
                return false;
    return true;
}

#ifndef _WIN32
bool is_root()
{
    return geteuid() == 0;
}

/* whether the one who runs the programs has PATH now */
bool is_handed_over(const char *path)
{
    constexpr uid_t nobody = 65534;
    return !is_root() || chown(path, nobody, nobody) == 0;
}
#else
bool is_root()
{
    return false;
}

bool is_handed_over(const char *)
{
    return true;
}
#endif

/* builds and runs it: null, or what went wrong */
char *failure_of(const LibcxxTest &test, char *directory)
{
    const char *text = file_text(test.source, nullptr);
    const bool is_compiled_only = strstr(test.source, ".compile.");
    const bool is_an_error = strstr(test.source, ".compile.fail.cpp");
    char *image = text_format("%s/test", directory);
    common::vector<char *> words;
    for (const char *word : {"-stdlib=vroom", "-w"})
        words.push_back(text_dup(word));
    words.push_back(text_format("-std=c++%s", test.edition));
    words.push_back(text_dup(suite.options.level));
    words.push_back(text_format("-I%s", suite.support));
    std::string_view list;
    for (const char *key : {"ADDITIONAL_COMPILE_FLAGS",
                            "ADDITIONAL_COMPILE_FLAGS(has-fconstexpr-steps)"})
        for (const char *at = text; next_rule(&at, key, &list);) {
            char *flags =
                text_format("%.*s", static_cast<int>(list.size()), list.data());
            while (char *flag = strsep(&flags, " "))
                if (*flag)
                    words.push_back(flag);
        }
    words.push_back(test.source);
    if (is_compiled_only) {
        words.push_back(text_dup("-fsyntax-only"));
    } else {
        words.push_back(text_dup("-o"));
        words.push_back(image);
        words.push_back(text_dup("-lpthread"));
    }
    char *messages = nullptr;
    const int status = compile_capture(test.directory, words.data(),
                                       static_cast<int>(words.size()),
                                       &messages, nullptr, "v++");
    if (is_an_error)
        return status ? nullptr : text_dup("build: it compiles, and must not");
    if (status)
        return text_format("build: %s", text_or_empty(messages));
    if (is_compiled_only)
        return nullptr;

    for (const char *at = text; next_rule(&at, "FILE_DEPENDENCIES", &list);)
        while (!list.empty()) {
            const std::string_view part = take_part(&list);
            char *from =
                text_format("%s/%.*s", test.directory,
                            static_cast<int>(part.size()), part.data());
            char *to = text_format("%s/%s", directory, strrchr(from, '/') + 1);
            if (!port::file_copy(from, to) || !is_handed_over(to))
                return text_format("run: it has no %s", from);
        }
    char *log = text_format("%s/log", directory);
    const int fd = port::file_create(log);
    if (!is_handed_over(directory))
        return text_format("run: cannot give %s to nobody", directory);
    common::vector<char *> command;
    if (is_root())
        for (const char *word : {"/usr/bin/setpriv", "--reuid=65534",
                                 "--regid=65534", "--clear-groups"})
            command.push_back(text_dup(word));
    command.push_back(image);
    command.push_back(nullptr);
    port::ChildProcess child;
    port::ChildExit end;
    const bool started = port::process_start(command[0], command.data(), &child,
                                             directory, -1, fd, fd);
    port::file_close(fd);
    if (!started)
        return text_dup("run: it did not start");
    if (!port::process_wait(&child, suite.options.timeout_milliseconds, &end)) {
        port::process_kill(&child);
        port::process_wait(&child, -1, &end);
        return text_dup("run: it did not end");
    }
    if (end.signal || end.code)
        return text_format("run: status %d, signal %d: %s", end.code,
                           end.signal, file_text(log, nullptr));
    return nullptr;
}

char *judge(void *, const Instance &instance)
{
    const LibcxxTest &test = suite.tests[instance.index];
    /* (a directory for each: the images of all would fill a disk) */
    char *directory = text_format("%s/%d", suite.scratch, instance.index);
    if (!port::tree_make(directory))
        return text_format("cannot make %s", directory);
    char *failure = failure_of(test, directory);
    if (!suite.options.keep)
        port::tree_remove(directory);
    if (!test.known)
        return failure;
    if (failure)
        return nullptr;
    return text_format("it passes: remove its `//%% xfail` (%s)", test.known);
}

int run_libcxx(const Host &h, const Options &o)
{
    Collector collector;
    if (strcmp(h.os, "linux") != 0 || strcmp(h.cpu, "x86_64") != 0 || h.qemu) {
        collector.drop("libcxx: for x86-64 Linux so far");
        return collector_run("libcxx", collector, judge, nullptr, o, true);
    }
    suite.options = o;
    suite.has_english = !access("/usr/lib/locale/en_US.utf8", R_OK);
    char *root = text_format("%s/src/test/libcxx", h.source_root);
    suite.support = text_format("%s/support", root);
    const char *out = o.out_directory;
    if (!out)
        out = text_format("%s/build", h.source_root);
    suite.scratch = text_format("%s/libcxx", out);
    char *programs = text_format("%s/std", root);
    const std::array<const char *, 2> suffixes = {".pass.cpp",
                                                  ".compile.fail.cpp"};
    common::vector<char *> files;
    files_below(programs, suffixes.data(), suffixes.size(), &files);
    int known = 0;
    for (const char *file : files) {
        char *path = text_format("%s/%s", programs, file);
        const char *text = file_text(path, nullptr);
        if (!text) {
            fprintf(stderr, "libcxx: cannot read %s\n", path);
            return 2;
        }
        DirectiveSpec directives;
        char *error = nullptr;
        if (!directives_parse(text, path, &directives, &error)) {
            fprintf(stderr, "libcxx: %s\n", error);
            return 2;
        }
        char *directory = text_dup(path);
        *strrchr(directory, '/') = 0;
        for (const char *edition : Editions) {
            if (!is_for(text, atoi(edition)))
                continue;
            Options here = o;
            here.edition = edition;
            LibcxxTest test = {
                .source = path, .directory = directory, .edition = edition};
            if (const DirectiveXfail *x = directive_xfail(directives, h, here))
                test.known = x->bug ? x->bug : x->why;
            known += test.known != nullptr;
            collector.test(text_format("%s c++%s", file, edition));
            suite.tests.push_back(test);
        }
    }
    if (!o.list)
        printf("libcxx: %d of %d are known to fail (`//%% xfail`), and pass "
               "when they do\n",
               known, static_cast<int>(suite.tests.size()));
    return collector_run("libcxx", collector, judge, nullptr, o, true);
}

Suite libcxx_suite = {
    .name = "libcxx",
    .covers = "src/test/libcxx src/headers/cxx src/runtime/cxx",
    .about = "libc++'s tests of the standard on vroom's own C++ library, in "
             "C++17 and C++20 (src/test/libcxx)",
    .run = run_libcxx};
SuiteRegistration libcxx_registration(&libcxx_suite);

} // namespace

} // namespace vtest_suite
