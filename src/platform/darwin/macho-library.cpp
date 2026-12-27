/*
 * macho-library.cpp: the exports of a dynamic library a Mach-O link names.
 *
 * A .tbd file (tapi-tbd version 4, a subset of YAML) is a list of documents:
 * the library, then those of its re-exported libraries that only it uses.
 * Of a document we read its install-name and current-version, the libraries
 * it re-exports and, of its exports and reexports, each `symbols:`,
 * `weak-symbols:` and `thread-local-symbols:` list whose `targets:` have an
 * arm64 macOS one (arm64 links against arm64e's).  A re-exported library with
 * no document in the file is read from the SDK: dyld finds its symbols
 * through the library that names it, so they count as that one's.
 *
 * A dylib (thin, or the arm64 slice of a universal one) gives its LC_ID_DYLIB
 * and the external definitions of its symbol table.
 */
#include "macho-library.h"
#include "common/span.h"
#include "common/vector.h"
#include "port/fd.h"
#include "port/file.h"
#include "port/sync.h"
#include "port/task.h"

#include <algorithm>
#include <array>
#include <bit>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>

namespace ld
{

namespace
{

constexpr uint32_t MachoMagic64 = 0xfeedfacf;
constexpr uint32_t MachoCpuArm64 = 0x0100000c;
constexpr uint32_t MachoExecute = 2, MachoDylib = 6, MachoDylibStub = 9;
constexpr uint32_t LoadCommandSymtab = 2, LoadCommandIdDylib = 0xd,
                   LoadCommandReexportDylib = 0x8000001f;
constexpr size_t SymbolSize = 16;
constexpr uint8_t WeakDefinition = 0x80; /* of n_desc */

uint32_t load_word(const char *at)
{
    uint32_t word = 0;
    memcpy(&word, at, sizeof word);
    return word;
}

/* one library being read: the files it came from stay in memory, the names
   in `exports` point into them */
struct Reading {
    const char *sdk = nullptr;
    MachoLibrary *library = nullptr;
    common::vector<std::string_view> read;      /* install names */
    common::vector<std::string_view> reexports; /* to read, in the SDK */
    const char *why = nullptr;

    ~Reading()
    {
        read.release();
        reexports.release();
    }
    void export_name(std::string_view name, bool weak) const
    {
        common::StringKey key =
            common::string_key(name.data(), static_cast<uint32_t>(name.size()));
        library->exports.insert(key);
        if (weak)
            library->weak_exports.insert(key);
    }
    bool has_read(std::string_view install) const
    {
        return std::ranges::any_of(
            read, [&](std::string_view one) { return one == install; });
    }
};

bool is_separator(char ch)
{
    return ch == ' ' || ch == ',' || ch == '\n' || ch == '\r';
}

/* a scalar, without its quotes */
std::string_view unquoted(std::string_view text)
{
    while (!text.empty() && is_separator(text.front()))
        text.remove_prefix(1);
    while (!text.empty() && is_separator(text.back()))
        text.remove_suffix(1);
    if (text.size() >= 2 && (text.front() == '\'' || text.front() == '"') &&
        text.back() == text.front())
        text = text_part(text, 1, text.size() - 2);
    return text;
}

/* EACH item of the list that starts after AT in TEXT; where it ends */
template <class Each>
size_t list_items(std::string_view text, size_t at, Each each)
{
    size_t open = text.find('[', at);
    if (open == std::string_view::npos || open > text.find('\n', at))
        return at;
    for (at = open + 1; at < text.size();) {
        if (is_separator(text[at])) {
            at++;
            continue;
        }
        if (text[at] == ']')
            return at + 1;
        size_t end = at;
        if (text[at] == '\'' || text[at] == '"') {
            end = text.find(text[at], at + 1);
            if (end == std::string_view::npos)
                return text.size();
            each(text_part(text, at + 1, end - at - 1));
            at = end + 1;
            continue;
        }
        while (end < text.size() && !is_separator(text[end]) &&
               text[end] != ']')
            end++;
        each(text_part(text, at, end - at));
        at = end;
    }
    return at;
}

bool is_arm64_macos(std::string_view target)
{
    return target == "arm64-macos" || target == "arm64e-macos";
}

void stub_read(Reading &reading, std::string_view text)
{
    bool for_arm64 = false;
    bool first = !reading.library->install; /* the library itself */
    for (size_t at = 0; at < text.size();) {
        size_t start = at;
        while (start < text.size() &&
               (text[start] == ' ' || text[start] == '-'))
            start++;
        size_t end = text.find('\n', start);
        if (end == std::string_view::npos)
            end = text.size();
        at = end + 1;
        std::string_view line = text_part(text, start, end - start);
        size_t colon = line.find(':');
        if (colon == std::string_view::npos)
            continue;
        std::string_view key = text_part(line, 0, colon);
        std::string_view value = unquoted(text_part(line, colon + 1));
        size_t list = start + colon + 1;
        auto items = [&](auto each) {
            size_t after = list_items(text, list, each);
            at = std::max(at, after);
        };
        if (key == "targets") {
            for_arm64 = false;
            items([&](std::string_view target) {
                for_arm64 = for_arm64 || is_arm64_macos(target);
            });
        } else if (key == "install-name") {
            reading.read.push_back(value);
            if (first) {
                reading.library->install = strndup(value.data(), value.size());
                first = false;
            }
        } else if (key == "current-version" && reading.read.size() == 1) {
            std::array<char, 32> version{};
            memcpy(version.data(), value.data(),
                   std::min(value.size(), version.size() - 1));
            if (!reading.library->version)
                reading.library->version = macho_version_parse(version.data());
        } else if (key == "libraries") {
            items([&](std::string_view name) {
                if (for_arm64)
                    reading.reexports.push_back(name);
            });
        } else if (key == "symbols" || key == "weak-symbols" ||
                   key == "thread-local-symbols") {
            items([&](std::string_view name) {
                if (for_arm64)
                    reading.export_name(name, key == "weak-symbols");
            });
        }
    }
}

/* the arm64 image in FILE, all of it or a universal file's slice */
std::string_view arm64_image(std::string_view file)
{
    auto big = [&](size_t at) {
        return std::byteswap(load_word(file.data() + at));
    };
    if (file.size() < 8 || big(0) != 0xcafebabe)
        return file;
    uint32_t count = big(4);
    for (uint32_t i = 0; i < count && 8 + size_t{20} * (i + 1) <= file.size();
         i++) {
        size_t entry = 8 + size_t{20} * i;
        uint32_t offset = big(entry + 8), size = big(entry + 12);
        if (big(entry) == MachoCpuArm64 && offset <= file.size() &&
            size <= file.size() - offset)
            return text_part(file, offset, size);
    }
    return {};
}

bool dylib_read(Reading &reading, std::string_view file)
{
    std::string_view image = arm64_image(file);
    auto word = [&](size_t at) { return load_word(image.data() + at); };
    if (image.size() < 32 || word(0) != MachoMagic64 ||
        word(4) != MachoCpuArm64 ||
        (word(12) != MachoDylib && word(12) != MachoDylibStub &&
         word(12) != MachoExecute)) {
        reading.why = "not an arm64 dynamic library";
        return false;
    }
    /* a command's string, at the offset its third word has */
    auto name_in = [&](size_t at, uint32_t size) {
        uint32_t offset = word(at + 8);
        if (offset >= size)
            return std::string_view();
        std::string_view name = text_part(image, at + offset, size - offset);
        return text_part(name, 0, name.find('\0'));
    };
    reading.why = "a malformed dynamic library";
    size_t at = 32;
    for (uint32_t i = 0; i < word(16); i++) {
        if (at + 8 > image.size())
            return false;
        uint32_t size = word(at + 4);
        if (size < 8 || size > image.size() - at)
            return false;
        if (word(at) == LoadCommandIdDylib && size >= 24) {
            std::string_view name = name_in(at, size);
            reading.read.push_back(name);
            if (!reading.library->install) {
                reading.library->install = strndup(name.data(), name.size());
                reading.library->version = word(at + 16);
            }
        }
        if (word(at) == LoadCommandReexportDylib && size >= 24)
            reading.reexports.push_back(name_in(at, size));
        if (word(at) == LoadCommandSymtab && size >= 24) {
            size_t symbols = word(at + 8), count = word(at + 12);
            size_t strings = word(at + 16), strings_size = word(at + 20);
            if (symbols > image.size() ||
                count > (image.size() - symbols) / SymbolSize ||
                strings > image.size() || strings_size > image.size() - strings)
                return false;
            std::string_view names = text_part(image, strings, strings_size);
            for (size_t k = 0; k < count; k++) {
                size_t symbol = symbols + k * SymbolSize;
                auto type = static_cast<uint8_t>(image[symbol + 4]);
                /* external, defined, no debugging entry, not private */
                if ((type & 0xe0) || !(type & 1) || !(type & 0x0e) ||
                    (type & 0x10) || word(symbol) >= names.size())
                    continue;
                std::string_view name = text_part(names, word(symbol));
                size_t length = name.find('\0');
                if (length == std::string_view::npos)
                    return false;
                auto description = static_cast<uint8_t>(image[symbol + 6]);
                reading.export_name(text_part(name, 0, length),
                                    description & WeakDefinition);
            }
        }
        at += size;
    }
    if (word(12) == MachoExecute && !reading.library->install)
        reading.library->install = "";
    if (!reading.library->install) {
        reading.why = "a dynamic library without an LC_ID_DYLIB";
        return false;
    }
    return true;
}

/* the file at PATH into the library: its own, or one it re-exports */
bool file_read(Reading &reading, const char *path)
{
    size_t size = 0;
    auto *text = static_cast<char *>(
        port::file_read(port::CURRENT_DIR, path, &size)); /* (kept) */
    if (!text) {
        reading.why = strerror(errno);
        return false;
    }
    std::string_view file(text, size);
    if (!file.starts_with("---"))
        return dylib_read(reading, file);
    stub_read(reading, file);
    if (!reading.library->install) {
        reading.why = "no install-name in it";
        return false;
    }
    return true;
}

/* an install name's stub or dylib: under the SDK, else where dyld finds it */
bool reexport_read(Reading &reading, std::string_view install)
{
    std::string_view stem = install;
    if (stem.ends_with(".dylib"))
        stem.remove_suffix(6);
    std::array<char, PATH_MAX> path{};
    snprintf(path.data(), path.size(), "%s%.*s.tbd", reading.sdk,
             static_cast<int>(stem.size()), stem.data());
    if (port::path_access(path.data(), port::ACCESS_READ)) {
        snprintf(path.data(), path.size(), "%.*s",
                 static_cast<int>(install.size()), install.data());
        if (port::path_access(path.data(), port::ACCESS_READ))
            return true; /* (what needs it is an undefined symbol) */
    }
    return file_read(reading, path.data());
}

common::vector<MachoLibrary *> libraries_read;
port::Mutex libraries_lock = PORT_MUTEX_INIT;

} // namespace

uint32_t macho_version_parse(const char *s)
{
    char *end = nullptr;
    uint32_t x = static_cast<uint32_t>(strtoul(s, &end, 10)) << 16;

    if (*end == '.')
        x |= (static_cast<uint32_t>(strtoul(end + 1, &end, 10)) & 0xff) << 8;
    if (*end == '.')
        x |= static_cast<uint32_t>(strtoul(end + 1, &end, 10)) & 0xff;
    return x;
}

const MachoLibrary *macho_library_open(const char *sdk, const char *path,
                                       const char **why)
{
    constexpr int64_t second = 1000000000;
    port::FileStat st{};
    int64_t modified = 0;
    if (!port::path_stat(path, &st))
        modified = st.st_mtim.tv_sec * second + st.st_mtim.tv_nsec;
    port::task_mutex_lock(&libraries_lock);
    MachoLibrary *library = nullptr;
    /* (a library that was linked again since is another one) */
    for (MachoLibrary *one : libraries_read)
        if (!strcmp(one->path, path) && one->modified == modified)
            library = one;
    if (!library) {
        library = static_cast<MachoLibrary *>(calloc(1, sizeof *library));
        Reading reading{.sdk = sdk,
                        .library = library,
                        .read = {},
                        .reexports = {},
                        .why = nullptr};
        bool ok = library && file_read(reading, path);
        for (uint32_t i = 0; ok && i < reading.reexports.size(); i++) {
            std::string_view install = reading.reexports[i];
            if (reading.has_read(install))
                continue;
            ok = reexport_read(reading, install);
            /* (its own install name may be another version's) */
            reading.read.push_back(install);
        }
        *why = reading.why;
        if (ok) {
            library->path = strdup(path);
            library->modified = modified;
            libraries_read.push_back(library);
        } else {
            library = nullptr;
        }
    }
    port::mutex_unlock(&libraries_lock);
    return library;
}

uint32_t macho_sdk_version_read(const char *sdk)
{
    std::array<char, PATH_MAX> path{};
    snprintf(path.data(), path.size(), "%s/SDKSettings.json", sdk);
    size_t size = 0;
    auto *text = static_cast<char *>(
        port::file_read(port::CURRENT_DIR, path.data(), &size));
    if (!text)
        return 0;
    static constexpr std::string_view key = R"("Version":")";
    uint32_t version = 0;
    size_t at = std::string_view(text, size).find(key);
    if (at != std::string_view::npos)
        version = macho_version_parse(text + at + key.size());
    free(text);
    return version;
}

} // namespace ld
