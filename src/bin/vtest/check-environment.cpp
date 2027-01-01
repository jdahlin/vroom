/*
 * vtest --check environment: a switch is an option, so no environment variable
 * of our own is read.
 *
 * In C++: the name given to getenv, and in src/command/, which has the
 * variables as a list, the one a `name` is compared with.  In CMake: $ENV{NAME}
 * and DEFINED ENV{NAME}.  In Python: os.environ and os.getenv.  In shell: a
 * name in capitals that the script itself gives no value.  A name has to be in `accepted`, and leaves it when
 * nothing reads it.  One that is computed is refused outside the files in
 * `computed`.
 */
#include <algorithm>
#include <array>
#include <string_view>
#include "source-check.h"

namespace vtest_check
{

namespace
{

/* what GCC, clang, make, Cargo, CMake, vcpkg, Emscripten, GitHub, Visual Studio
   or the system define: these stay */
constexpr auto accepted = std::to_array<std::string_view>({
    "AR",
    "BASH_SOURCE",
    "CARGO",
    "CARGO_BIN_NAME",
    "CARGO_CRATE_NAME",
    "CARGO_PRIMARY_PACKAGE",
    "CFLAGS",
    "CPATH",
    "CPLUS_INCLUDE_PATH",
    "CXX",
    "C_INCLUDE_PATH",
    "EMSCRIPTEN_ROOT",
    "EM_CONFIG",
    "GH_REPO",
    "GITHUB_OUTPUT",
    "GITHUB_PATH",
    "GLIBC_TUNABLES",
    "HOME",
    "INCLUDE",
    "LIB",
    "OUT_DIR",
    "PATH",
    "ProgramFiles(x86)",
    "SDKROOT",
    "SOURCE_DATE_EPOCH",
    "TMPDIR",
    "VCPKG_ROOT",
    "VSCMD_VER",
});

/* the files that read a variable whose name is computed */
constexpr auto computed = std::to_array<std::string_view>({
    "src/CMakeLists.txt",          /* CC and CXX, by language */
    "src/bin/vtest/test-list.cpp", /* to restore what a test was given */
    "src/frontend/rust/parse-builtin-macros.cpp", /* env!, the program's */
    "src/include/host-windows/host/posix.h",      /* setenv itself */
    "src/port/msvc-toolchain.cpp",                /* both ProgramFiles */
});

struct Reads {
    Context *c = nullptr;
    std::array<bool, accepted.size()> accepted_read = {};
    int refused = 0;
};

template <size_t N>
bool mark(const std::array<std::string_view, N> &names,
          std::array<bool, N> *read, std::string_view name)
{
    const auto at = std::ranges::find(names, name);
    if (at == names.end())
        return false;
    (*read)[static_cast<size_t>(at - names.begin())] = true;
    return true;
}

void name_read(Reads &reads, const SourceFile &f, int line,
               std::string_view name)
{
    if (mark(accepted, &reads.accepted_read, name))
        return;
    reads.c->print("%s:%d: reads the environment variable %.*s", f.path, line,
                   static_cast<int>(name.size()), name.data());
    reads.refused++;
}

void computed_read(Reads &reads, const SourceFile &f, int line)
{
    if (std::ranges::contains(computed, std::string_view(f.path)))
        return;
    reads.c->print("%s:%d: reads an environment variable whose name is "
                   "computed",
                   f.path, line);
    reads.refused++;
}

/* the string literal at p, without its quotes; empty: none */
std::string_view literal_at(const char *p, const char *end)
{
    if (p == end || *p != '"')
        return {};
    const char *close = std::find(p + 1, end, '"');
    return {p + 1, close};
}

bool is_variable_name(std::string_view text)
{
    for (char c : text)
        if (!(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') && c != '_')
            return false;
    return text.size() > 1 && !(text[0] >= '0' && text[0] <= '9');
}

void scan_code(Reads &reads, const SourceFile &f)
{
    const bool in_command = starts_with(f.path, "src/command/");
    char *code = mask_code(f.text, f.size, ' ', 1, false);
    const char *end = code + f.size, *text_end = f.text + f.size;
    LineCounter lines = {.text = f.text};
    for (const char *p = code; p < end; p++) {
        if (!is_word(*p))
            continue;
        const char *stop = word_end(p, end);
        const std::string_view word = {p, stop};
        const auto position = static_cast<size_t>(p - code);
        /* (the literals are blank in `code`, at the same places) */
        const char *after = skip_space(f.text + (stop - code), text_end);
        if ((word == "getenv" || word == "secure_getenv" ||
             word == "GetEnvironmentVariableA") &&
            after < text_end && *after == '(') {
            const std::string_view name =
                literal_at(skip_space(after + 1, text_end), text_end);
            if (name.empty())
                computed_read(reads, f, lines.at(position));
            else
                name_read(reads, f, lines.at(position), name);
        } else if (in_command && word == "name" && after < text_end &&
                   *after == '=') {
            after += 1 + (after[1] == '=');
            const std::string_view name =
                literal_at(skip_space(after, text_end), text_end);
            if (is_variable_name(name))
                name_read(reads, f, lines.at(position), name);
        }
        p = stop - 1;
    }
    free(code);
}

void scan_cmake(Reads &reads, const SourceFile &f)
{
    const char *end = f.text + f.size;
    LineCounter lines = {.text = f.text};
    for (const char *p = f.text; p < end; p++) {
        if (*p == '#' && (p == f.text || is_space(p[-1]))) {
            p = std::find(p, end, '\n');
            continue;
        }
        const std::string_view rest = {p, end};
        /* (one that is set is the build's own, for what it starts) */
        if (rest.starts_with("set(ENV{")) {
            p += strlen("set(ENV{") - 1;
            continue;
        }
        if (!rest.starts_with("ENV{"))
            continue;
        const int line = lines.at(static_cast<size_t>(p - f.text));
        p += strlen("ENV{");
        common::Buffer name = {};
        bool is_computed = false;
        for (; p < end && *p != '}' && *p != '\n'; p++) {
            is_computed |= *p == '$';
            if (*p != '\\')
                common::buffer_format_append(&name, "%c", *p);
        }
        if (is_computed)
            computed_read(reads, f, line);
        else
            name_read(reads, f, line, {name.p, name.n});
        free(name.p);
    }
}

/* os.environ.get('NAME'), os.environ['NAME'] and os.getenv('NAME'); the whole
   of os.environ is what a program passes on */
void scan_python(Reads &reads, const SourceFile &f)
{
    const char *end = f.text + f.size;
    LineCounter lines = {.text = f.text};
    for (const char *p = f.text; p < end; p++) {
        if (*p == '#' && (p == f.text || is_space(p[-1]))) {
            p = std::find(p, end, '\n');
            continue;
        }
        if (!is_word(*p))
            continue;
        const char *stop = word_end(p, end);
        const std::string_view word = {p, stop};
        const int line = lines.at(static_cast<size_t>(p - f.text));
        const bool tested =
            std::string_view(f.text, static_cast<size_t>(p - f.text))
                .ends_with(" in os.");
        p = stop - 1;
        if (word != "environ" && word != "getenv")
            continue;
        const char *after = stop;
        if (word == "environ" && after < end && *after == '.')
            after = word_end(after + 1, end);
        if (after == end || (*after != '(' && *after != '[')) {
            if (tested)
                computed_read(reads, f, line);
            continue;
        }
        after = skip_space(after + 1, end);
        if (after < end && (*after == '\'' || *after == '"')) {
            const char *close = std::find(after + 1, end, *after);
            name_read(reads, f, line, {after + 1, close});
        } else {
            computed_read(reads, f, line);
        }
    }
}

/* does a line other than the one at `line` give the variable a value: NAME=,
   `for NAME in` or `read NAME`? */
bool shell_assigns(const SourceFile &f, std::string_view name,
                   const char *line_start, const char *line_stop)
{
    const std::string_view text = {f.text, f.size};
    for (size_t at = text.find(name); at != std::string_view::npos;
         at = text.find(name, at + 1)) {
        const char *p = f.text + at;
        const std::string_view before = {f.text, at};
        if (!before.empty() && (is_word(before.back()) ||
                                before.back() == '$' || before.back() == '{'))
            continue;
        const std::string_view rest = {p + name.size(), f.text + f.size};
        const bool elsewhere = p < line_start || p >= line_stop;
        if ((elsewhere && (rest.starts_with("=") || rest.starts_with("+="))) ||
            (before.ends_with("for ") && rest.starts_with(" in ")) ||
            before.ends_with("read ") || before.ends_with("read -r "))
            return true;
    }
    return false;
}

void scan_shell(Reads &reads, const SourceFile &f)
{
    const char *end = f.text + f.size;
    LineCounter lines = {.text = f.text};
    const char *line_start = f.text;
    for (const char *p = f.text; p < end; p++) {
        if (*p == '\n')
            line_start = p + 1;
        if (*p == '#' && (p == f.text || is_space(p[-1]))) {
            p = std::find(p, end, '\n');
            line_start = p + 1;
            continue;
        }
        if (*p == '\\') {
            p++;
            continue;
        }
        if (*p != '$')
            continue;
        const char *from = p + 1;
        if (from < end && *from == '{')
            from++;
        const char *stop = from;
        while (stop < end && is_word(*stop))
            stop++;
        const std::string_view name = {from, stop};
        if (!is_variable_name(name))
            continue;
        if (!shell_assigns(f, name, line_start, std::find(p, end, '\n')))
            name_read(reads, f, lines.at(static_cast<size_t>(p - f.text)),
                      name);
        p = stop - 1;
    }
}

/* the names of a list that nothing reads any more */
template <size_t N>
int outdated(Context &c, const std::array<std::string_view, N> &names,
             const std::array<bool, N> &read)
{
    int count = 0;
    for (size_t i = 0; i < N; i++) {
        if (read[i])
            continue;
        c.print("%.*s: nothing reads it, so its row in check-environment.cpp "
                "goes",
                static_cast<int>(names[i].size()), names[i].data());
        count++;
    }
    return count;
}

int run_environment(Context &c)
{
    /* (the run-time libraries read what the programs they are part of may) */
    const std::array code_skipped = {"src/test/", "src/headers/",
                                     "src/runtime/", "src/third_party/"};
    constexpr std::array<const char *, 5> code_suffixes = {".cpp", ".cppm",
                                                           ".h", ".inc", ".c"};
    const Selection code{.prefix = "src/",
                         .suffixes = code_suffixes.data(),
                         .suffix_count = code_suffixes.size(),
                         .skips = code_skipped.data(),
                         .skip_count = code_skipped.size()};
    const Selection fuzzers{.prefix = "src/test/fuzz/",
                            .suffixes = code_suffixes.data(),
                            .suffix_count = code_suffixes.size()};
    const std::array script_skipped = {"src/test/check/", "src/third_party/"};
    constexpr std::array<const char *, 4> script_suffixes = {
        ".cmake", "CMakeLists.txt", ".py", ".sh"};
    const Selection scripts{.prefix = "",
                            .suffixes = script_suffixes.data(),
                            .suffix_count = script_suffixes.size(),
                            .skips = script_skipped.data(),
                            .skip_count = script_skipped.size()};
    Reads reads = {.c = &c};
    for (const SourceFile &f : c.tree) {
        if (selected(code, f.path) || selected(fuzzers, f.path))
            scan_code(reads, f);
        if (!selected(scripts, f.path))
            continue;
        if (ends_with(f.path, ".py"))
            scan_python(reads, f);
        else if (ends_with(f.path, ".sh"))
            scan_shell(reads, f);
        else
            scan_cmake(reads, f);
    }
    int old = 0;
    if (!c.partial)
        old = outdated(c, accepted, reads.accepted_read);
    if (reads.refused)
        c.print("environment: %d of our own: a switch is a command-line "
                "option, or a CMake cache option",
                reads.refused);
    else
        c.print("environment: none of our own");
    return verdict(reads.refused || old);
}

Check environment = {.name = "environment",
                     .about = "no environment variable of our own",
                     .run = run_environment};
CheckRegistration environment_registration(&environment);

} // namespace

} // namespace vtest_check
