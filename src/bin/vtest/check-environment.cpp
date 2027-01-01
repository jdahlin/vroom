/*
 * vtest --check environment: a switch is an option, so no environment variable
 * is read that was not read before.
 *
 * In C++: the name given to getenv, and in src/command/, which has the
 * variables as a list, the one a `name` is compared with.  In CMake: $ENV{NAME}
 * and DEFINED ENV{NAME}.  A name has to be in `accepted` or `ours`, and leaves
 * its list when nothing reads it.  One that is computed is refused outside the
 * files in `computed`.
 */
#include <algorithm>
#include <array>
#include <string_view>
#include "source-check.h"

namespace vtest_check
{

namespace
{

/* what GCC, clang, Cargo, CMake, Visual Studio or the system define: these stay */
constexpr auto accepted = std::to_array<std::string_view>({
    "CARGO",
    "CARGO_BIN_NAME",
    "CARGO_CRATE_NAME",
    "CARGO_PRIMARY_PACKAGE",
    "CPATH",
    "CPLUS_INCLUDE_PATH",
    "CXX",
    "C_INCLUDE_PATH",
    "GLIBC_TUNABLES",
    "INCLUDE",
    "LIB",
    "OUT_DIR",
    "PATH",
    "ProgramFiles(x86)",
    "SDKROOT",
    "SOURCE_DATE_EPOCH",
    "TMPDIR",
    "VSCMD_VER",
});

// TODO: #2384 remove each of these, or turn it into a command-line option
constexpr auto ours = std::to_array<std::string_view>({
    /* the compiler and the linker */
    "VCC_CRC",
    "VCC_DC_MAX_MB",
    "VCC_DIAG_DOCS",
    "VCC_EAGER",
    "VCC_EMIT_REPEAT",
    "VCC_EMIT_STATS",
    "VCC_JOBS",
    "VCC_LAZY_REPORT",
    "VCC_LEX_SIMD",
    "VCC_NODC",
    "VCC_NOOPT",
    "VCC_OBJ_TEXT",
    "VCC_REC_STATS",
    "VCC_SYNTAX_RELEASE_CHECK",
    "VCC_TEST_DELAYED_BUG",
    "VCC_TEST_EXCEPTIONS_LOWERING",
    "VCC_TEST_VBUG",
    "VCC_TRACK_DIAG",
    "VCC_VMREG_CHECK",
    "VCC_VMREG_STATS",
    "VLD_REPEAT",
    "VLD_TIME",
    "VLEX_IO_THREADS",
    "VXX_HC_DEBUG",
    "VXX_HC_MAX_MB",
    "VXX_HC_PUB",
    "VXX_NODIRCACHE",
    "VXX_NOHC",
    "VXX_NOPREFETCH",
    /* the tests */
    "LIBCXX_INC",
    "LLVM",
    "NOINTERN",
    "PMC",
    "PREFETCH",
    "VCC_BIN",
    "VCC_BUILD",
    "VCC_SPEC",
    "VCC_TIMEOUT_SCALE",
    "VROOM_WORK",
    "VTEST_AFTER",
    "VTEST_DUMP",
    "VTEST_EXEC",
    "VTEST_INTRINSICS_INCLUDE",
    "VTEST_KEEP_KB",
    "VTEST_LINKER",
    "VTEST_MUTANTS",
    "VTEST_PROGRAMS",
    "VTEST_QEMU",
    "VTEST_QEMU_BIN",
    "VTEST_QEMU_SYSROOT",
    "VTEST_ROOT",
    "VTEST_SAVE",
    "VTEST_SEED",
    "VTEST_STRIDE",
    "VTEST_TIMES",
    /* the build */
    "CI_FULL",
});

/* the files that read a variable whose name is computed */
constexpr auto computed = std::to_array<std::string_view>({
    "src/CMakeLists.txt",           /* CC and CXX, by language */
    "src/bin/vtest/run-record.cpp", /* what a run's record says was set */
    "src/bin/vtest/test-list.cpp",  /* to restore what a test was given */
    "src/frontend/rust/parse-builtin-macros.cpp", /* env!, the program's */
    "src/include/host-windows/host/posix.h",      /* setenv itself */
    "src/port/msvc-toolchain.cpp",                /* both ProgramFiles */
});

struct Reads {
    Context *c = nullptr;
    std::array<bool, accepted.size()> accepted_read = {};
    std::array<bool, ours.size()> ours_read = {};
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
    if (mark(accepted, &reads.accepted_read, name) ||
        mark(ours, &reads.ours_read, name))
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
    const std::array skipped = {"src/test/", "src/headers/", "src/runtime/",
                                "src/third_party/"};
    constexpr std::array<const char *, 6> suffixes = {
        ".cpp", ".cppm", ".h", ".inc", ".cmake", "CMakeLists.txt"};
    const Selection s{.prefix = "src/",
                      .suffixes = suffixes.data(),
                      .suffix_count = suffixes.size(),
                      .skips = skipped.data(),
                      .skip_count = skipped.size()};
    Reads reads = {.c = &c};
    for (const SourceFile &f : c.tree) {
        if (!selected(s, f.path))
            continue;
        if (ends_with(f.path, ".cmake") || ends_with(f.path, ".txt"))
            scan_cmake(reads, f);
        else
            scan_code(reads, f);
    }
    int old = 0;
    if (!c.partial)
        old = outdated(c, accepted, reads.accepted_read) +
              outdated(c, ours, reads.ours_read);
    if (reads.refused)
        c.print("environment: %d new: a switch is a command-line option, or a "
                "CMake cache option",
                reads.refused);
    else
        c.print("environment: 0 new");
    return verdict(reads.refused || old);
}

Check environment = {.name = "environment",
                     .about = "no new environment variable",
                     .run = run_environment};
CheckRegistration environment_registration(&environment);

} // namespace

} // namespace vtest_check
