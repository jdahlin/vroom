/*
 * target-query.cpp: clang's __is_target_arch, __is_target_os, __is_target_vendor and
 * __is_target_environment: the operand against the part of the target's triple it names.
 *
 * Case does not count, nor does a version behind a name (macos11, android21, msvc19.44).
 * Several spellings mean one architecture or system (arm64 and aarch64, macosx and macos).
 * A part the triple does not write is `unknown`.  vcc has no Mac Catalyst target, so the
 * __is_target_variant_* questions are always 0.
 */
module;

#include <array>
#include <stddef.h>
#include <string_view>

module pp;

import :internal;

extern "C++" {

namespace pp
{

struct TargetSpelling {
    std::string_view written, means;
};

static constexpr std::array architecture_spellings = {
    TargetSpelling{.written = "amd64", .means = "x86_64"},
    TargetSpelling{.written = "x86_64h", .means = "x86_64"},
    TargetSpelling{.written = "arm64", .means = "aarch64"}};

static constexpr std::array system_spellings = {
    TargetSpelling{.written = "win32", .means = "windows"},
    TargetSpelling{.written = "mingw", .means = "windows"},
    TargetSpelling{.written = "macosx", .means = "macos"},
    TargetSpelling{.written = "darwin", .means = "macos"}};

static bool names_equal(std::string_view a, std::string_view b)
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); i++) {
        char x = a[i], y = b[i];

        if (x >= 'A' && x <= 'Z')
            x = static_cast<char>(x + ('a' - 'A'));
        if (y >= 'A' && y <= 'Z')
            y = static_cast<char>(y + ('a' - 'A'));
        if (x != y)
            return false;
    }
    return true;
}

/* the name without the version behind it */
static std::string_view version_removed(std::string_view name)
{
    while (!name.empty() &&
           ((name.back() >= '0' && name.back() <= '9') || name.back() == '.'))
        name.remove_suffix(1);
    return name;
}

static std::string_view
architecture_canonical(std::string_view name) /* (its digits are its name) */
{
    for (const TargetSpelling &spelling : architecture_spellings)
        if (names_equal(name, spelling.written))
            return spelling.means;
    return name;
}

static std::string_view system_canonical(std::string_view written)
{
    /* (win32's digits are its name) */
    if (names_equal(written, "win32"))
        return "windows";
    std::string_view name = version_removed(written);
    for (const TargetSpelling &spelling : system_spellings)
        if (names_equal(name, spelling.written))
            return spelling.means;
    return name;
}

static bool is_system(std::string_view name)
{
    std::string_view canonical = system_canonical(name);
    return names_equal(canonical, "linux") ||
           names_equal(canonical, "windows") ||
           names_equal(canonical, "macos") ||
           names_equal(canonical, "emscripten") ||
           names_equal(canonical, "wasi") || names_equal(canonical, "wasip");
}

struct TargetParts {
    std::string_view architecture, vendor = "unknown", system = "unknown",
                                   environment = "unknown";
};

/* the parts of `triple`, whose vendor (x86_64-linux-gnu) and environment may be left out */
static TargetParts target_parts(std::string_view triple)
{
    TargetParts parts;
    bool have_system = false;

    for (int i = 0; !triple.empty(); i++) {
        size_t dash = triple.find('-');
        std::string_view word = triple.substr(0, dash);

        if (dash == std::string_view::npos)
            triple = {};
        else
            triple.remove_prefix(dash + 1);
        if (i == 0) {
            parts.architecture = architecture_canonical(word);
        } else if (have_system) {
            parts.environment = version_removed(word);
        } else if (is_system(word)) {
            have_system = true;
            parts.system = system_canonical(word);
            if (names_equal(version_removed(word), "mingw"))
                parts.environment = "gnu";
            else if (names_equal(parts.system, "windows"))
                parts.environment = "msvc";
        } else {
            parts.vendor = word;
        }
    }
    return parts;
}

int target_query_answer(const pp::Opts *options, int query, const char *operand)
{
    if (!options->target_triple)
        return 0;
    TargetParts parts = target_parts(options->target_triple);

    switch (query) {
    case pp::PpBuiltinIsTargetArchitecture:
        return static_cast<int>(
            names_equal(architecture_canonical(operand), parts.architecture));
    case pp::PpBuiltinIsTargetOs:
        /* (a triple's spelling of windows, which clang does not take for one as an operand) */
        if (names_equal(version_removed(operand), "mingw"))
            return 0;
        return static_cast<int>(
            names_equal(system_canonical(operand), parts.system));
    case pp::PpBuiltinIsTargetVendor:
        return static_cast<int>(names_equal(operand, parts.vendor));
    case pp::PpBuiltinIsTargetEnvironment:
        return static_cast<int>(
            names_equal(version_removed(operand), parts.environment));
    default:
        return 0;
    }
}

} // namespace pp

} // extern "C++"
