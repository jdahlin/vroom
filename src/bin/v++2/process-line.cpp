/* process-line.cpp: this process as a command line (process-line.h). */
#include "process-line.h"

#include <array>
#include <limits.h>
#include <time.h>

#include "port/fd.h"
#include "port/process.h"

namespace vxx2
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

/* where the compiler's own headers are, without "include"; empty: this build
   knows none */
static std::string_view resource_directory()
{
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
               .resource_directory = resource_directory(),
               .windows = vroom::windows_places_find(to.storage),
               .now = static_cast<int64_t>(time(nullptr))};
}

void standard_input_read(common::Owned<common::vector<char>> &text)
{
    std::array<char, 1 << 16> part{};
    for (;;) {
        const ptrdiff_t size =
            port::file_read_bytes(0, part.data(), part.size());
        if (size <= 0)
            return;
        text.append_range(
            std::string_view(part.data(), static_cast<size_t>(size)));
    }
}

} // namespace vxx2
