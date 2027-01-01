/*
 * module-file.cpp: vcc's module file, written and read (module-file.h).
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string_view>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

static constexpr std::string_view magic = "VCCPCM 1\n";
static constexpr std::string_view module_keyword = "__preprocessed_module";

/* the first line of `text`, which is taken off it */
static std::string_view take_line(std::string_view &text)
{
    size_t length = text.find('\n');
    std::string_view line = text;
    if (length == text.npos) {
        text = {};
    } else {
        line = {text.data(), length};
        text.remove_prefix(length + 1);
    }
    return line;
}

static bool take_prefix(std::string_view &text, std::string_view prefix)
{
    if (!text.starts_with(prefix))
        return false;
    text.remove_prefix(prefix.size());
    return true;
}

/* a decimal number at the start of `text`, which is taken off it */
static Optional<size_t> take_number(std::string_view &text)
{
    size_t value = 0;
    size_t digits = 0;
    while (digits < text.size() && text[digits] >= '0' && text[digits] <= '9') {
        /* (no file is as long as this) */
        if (value > SIZE_MAX / 100)
            return none_value;
        value = value * 10 + static_cast<size_t>(text[digits] - '0');
        digits++;
    }
    if (!digits)
        return none_value;
    text.remove_prefix(digits);
    return value;
}

/* phase 4 leaves such a declaration on a line of its own ([cpp.module],
   [cpp.import]): the preprocessing keyword is spelled as clang's -E prints
   it, so no other line begins so.  Its attributes are left out */
bool module_line_next(std::string_view &text, ModuleLine &line,
                      common::Buffer &name)
{
    while (!text.empty()) {
        std::string_view rest = take_line(text);
        while (take_prefix(rest, " ")) {
        }
        line.exported = take_prefix(rest, "export ");
        while (line.exported && take_prefix(rest, " ")) {
        }
        if (take_prefix(rest, module_keyword))
            line.kind = ModuleLineKind::Module;
        else if (take_prefix(rest, "__preprocessed_import"))
            line.kind = ModuleLineKind::Import;
        else
            continue;
        name.n = 0;
        for (char c : rest) {
            if (c == ';' || c == '[')
                break;
            if (c != ' ' && c != '\t')
                common::buffer_append(&name, &c, 1);
        }
        if (!name.n || name.p[0] == '<' || name.p[0] == '"')
            continue;
        if (line.kind == ModuleLineKind::Module && name.p[0] == ':')
            continue;
        return true;
    }
    return false;
}

/* [module.unit]/2, /3: the name of an interface unit or a partition */
static bool append_module_name(std::string_view text, common::Buffer &out)
{
    common::Buffer name = {};
    ModuleLine line{};
    bool found = false;
    while (!found && module_line_next(text, line, name))
        found = line.kind == ModuleLineKind::Module;
    std::string_view named{name.p, name.n};
    bool importable = found && (line.exported || named.contains(':'));
    if (importable)
        common::buffer_append(&out, name.p, name.n);
    common::buffer_release(&name);
    return importable;
}

/* the keyword of `module;` in a unit's text; npos: it has none */
static size_t fragment_keyword(std::string_view text)
{
    for (size_t at = text.find(module_keyword); at != text.npos;
         at = text.find(module_keyword, at + 1)) {
        bool is_first = !at || text[at - 1] == '\n';
        size_t next = text.find_first_not_of(' ', at + module_keyword.size());
        if (is_first && next != text.npos && text[next] == ';')
            return at;
    }
    return text.npos;
}

bool module_file_make(const ModuleFileOptions &options, std::string_view text,
                      bool precompiled, common::Buffer &file)
{
    /* (the unit's own `module;` goes, and its line stays) */
    static constexpr std::string_view fragment = "__preprocessed_module ;\n";
    std::string_view before, header, rest = text;
    if (precompiled) {
        before = fragment;
        size_t at = fragment_keyword(text);
        if (at != text.npos) {
            header = {text.data(), at};
            rest.remove_prefix(text.find(';', at) + 1);
        }
    }
    std::array<char, 64> line;
    common::buffer_append(&file, magic.data(), magic.size());
    snprintf(line.data(), line.size(), "language %d %d\nmodule ",
             options.edition, static_cast<int>(options.gnu));
    common::buffer_string_append(&file, line.data());
    if (!append_module_name(rest, file))
        return false;
    snprintf(line.data(), line.size(), "\ntext %zu\n",
             before.size() + header.size() + rest.size());
    common::buffer_string_append(&file, line.data());
    for (std::string_view part : {before, header, rest})
        common::buffer_append(&file, part.data(), part.size());
    return true;
}

Optional<ModuleFile> module_file_read(std::string_view file)
{
    ModuleFile read{};
    if (!take_prefix(file, magic) || !take_prefix(file, "language "))
        return none_value;
    auto edition = take_number(file);
    if (!edition || !take_prefix(file, " "))
        return none_value;
    auto gnu = take_number(file);
    if (!gnu || !take_prefix(file, "\nmodule "))
        return none_value;
    read.options = {.edition = static_cast<int>(*edition), .gnu = *gnu != 0};
    read.name = take_line(file);
    if (read.name.empty() || !take_prefix(file, "text "))
        return none_value;
    auto length = take_number(file);
    if (!length || !take_prefix(file, "\n") || file.size() != *length)
        return none_value;
    read.text = file;
    return read;
}

} // namespace cplusplus

} // extern "C++"
