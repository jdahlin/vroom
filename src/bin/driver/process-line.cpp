/* process-line.cpp: this process as a command line (process-line.h). */
#include "process-line.h"

#include <array>
#include <limits.h>
#include <time.h>

#include "port/fd.h"
#include "port/path.h"
#include "port/process.h"

namespace driver
{

/* what no --target means */
#if defined(_WIN32)
static constexpr std::string_view host_triple = "x86_64-pc-windows-msvc";
#elif defined(__APPLE__)
static constexpr std::string_view host_triple = "arm64-apple-darwin";
#elif defined(__x86_64__)
static constexpr std::string_view host_triple = "x86_64-unknown-linux-gnu";
#else
static constexpr std::string_view host_triple = "aarch64-unknown-linux-gnu";
#endif

/* an installed vroom has its headers beside itself, wherever it was moved:
   bin/v++ and lib/vcc (cmake/install.cmake).  Empty: this is a build tree */
static std::string_view installed_directory(vroom::Storage &storage)
{
    std::array<char, PATH_MAX> program{};
    if (port::process_executable(program.data(), program.size()) <= 0)
        return {};
    for (int part = 0; part < 2; part++) { /* v++, then bin */
        char *slash = port::path_last_separator(program.data());
        if (!slash)
            return {};
        *slash = 0;
    }
    const std::string_view directory =
        storage.text_join({program.data(), "/lib/vcc"});
    if (port::path_access(storage.text_join({directory, "/headers"}).data(),
                          port::ACCESS_EXISTS))
        return {};
    return directory;
}

/* where the compiler's own headers are, without "include"; empty: this build
   knows none */
static std::string_view resource_directory(vroom::Storage &storage)
{
    if (const std::string_view installed = installed_directory(storage);
        !installed.empty())
        return installed;
#ifdef VCC_RESDIR
    static constexpr std::string_view last = "/include";
    std::string_view directory = VCC_RESDIR;
    if (directory.ends_with(last))
        directory.remove_suffix(last.size());
    return directory;
#else
    return {};
#endif
}

/* where vroom's C++ library is; empty: this build knows none */
static std::string_view cxx_directory(vroom::Storage &storage)
{
    if (const std::string_view installed = installed_directory(storage);
        !installed.empty())
        return storage.text_join({installed, "/headers/cxx"});
#ifdef VCC_INCDIR
    return VCC_INCDIR "/cxx";
#else
    return {};
#endif
}

/* ... and its archive.  In a build tree it is beside the program */
static std::string_view cxx_runtime(vroom::Storage &storage)
{
    static constexpr std::string_view name = "/libv++.a";
    if (const std::string_view installed = installed_directory(storage);
        !installed.empty())
        return storage.text_join({installed, name});
    std::array<char, PATH_MAX> program{};
    if (port::process_executable(program.data(), program.size()) <= 0)
        return {};
    char *slash = port::path_last_separator(program.data());
    if (!slash)
        return {};
    *slash = 0;
    return storage.text_join({program.data(), name});
}

void process_line_read(int count, char **arguments, ProcessLine &to)
{
    for (int i = 0; i < count; i++)
        to.words.push_back(arguments[i]);
    for (char **entry = port::process_environment(); entry && *entry; entry++) {
        const std::string_view text = *entry;
        const size_t equals = text.find('=');
        if (equals == std::string_view::npos)
            continue;
        std::string_view value = text;
        value.remove_prefix(equals + 1);
        to.environment.push_back(
            {.name = {text.data(), equals}, .value = value});
    }
    std::array<char, PATH_MAX> directory{};
    std::string_view here;
    if (port::path_current_directory(directory.data(), directory.size()))
        here = to.storage.text_copy(directory.data());
    to.line = {.words = to.words,
               .environment = to.environment,
               .directory = here,
               .default_target = host_triple,
               .resource_directory = resource_directory(to.storage),
               .cxx_directory = cxx_directory(to.storage),
               .cxx_runtime = cxx_runtime(to.storage),
               .windows = vroom::windows_places_find(to.storage),
               .host_processor = vroom::host_processor_find,
               .now = static_cast<int64_t>(time(nullptr))};
}

void stream_read(int stream, common::Owned<common::vector<char>> &text)
{
    std::array<char, 1 << 16> part{};
    for (;;) {
        const ptrdiff_t size =
            port::file_read_bytes(stream, part.data(), part.size());
        if (size <= 0)
            return;
        text.append_range(
            std::string_view(part.data(), static_cast<size_t>(size)));
    }
}

} // namespace driver
