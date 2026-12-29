/*
 * clang-answers.cpp: what clang says about its toolchain, in its words.
 *
 * CMake, Meson and libtool read these texts, so they are clang's to the letter.
 */
#include <initializer_list>

#include "command/clang.h"

namespace command::clang
{

static void add(common::Buffer &text,
                std::initializer_list<std::string_view> parts)
{
    for (const std::string_view part : parts)
        common::buffer_append(&text, part.data(), part.size());
}

void search_directories_print(const vroom::Toolchain &toolchain,
                              std::string_view resource_directory,
                              common::Buffer &text)
{
    add(text, {"programs: =\nlibraries: =", resource_directory});
    /* (a list of Windows paths has colons in them) */
    const std::string_view separator =
        resource_directory.size() > 1 && resource_directory[1] == ':' ? ";"
                                                                      : ":";
    for (const std::string_view directory : toolchain.library_directories)
        add(text, {separator, directory});
    add(text, {"\n"});
}

void version_print(std::string_view triple, common::Buffer &text)
{
    add(text, {"vcc clang version ", version_number,
               " (vcc 1.0)\nTarget: ", triple, "\nThread model: posix\n"});
}

void toolchain_print(const vroom::Toolchain &toolchain, common::Buffer &text)
{
    for (const vroom::Candidate &candidate : toolchain.candidates)
        if (candidate.part == vroom::ToolchainPart::Gcc &&
            candidate.verdict != vroom::Verdict::Absent)
            add(text,
                {"Found candidate GCC installation: ", candidate.path, "\n"});
    if (!toolchain.compiler_directory.empty())
        add(text, {"Selected GCC installation: ", toolchain.compiler_directory,
                   "\n"});
}

/* the four lists a search goes through, one after the other */
enum class SearchList : uint8_t { Quote, User, System, Last };
static SearchList list_of(vroom::IncludeKind kind)
{
    switch (kind) {
    case vroom::IncludeKind::Quote:
        return SearchList::Quote;
    case vroom::IncludeKind::User:
    case vroom::IncludeKind::Framework:
        return SearchList::User;
    case vroom::IncludeKind::System:
    case vroom::IncludeKind::SystemC:
    case vroom::IncludeKind::SystemFramework:
        return SearchList::System;
    case vroom::IncludeKind::SystemLast:
        break;
    }
    return SearchList::Last;
}

static void
list_print(common::VspanRange<const vroom::IncludeDirectory> directories,
           SearchList list, common::Buffer &text)
{
    for (const vroom::IncludeDirectory &directory : directories) {
        if (list_of(directory.kind) != list)
            continue;
        const bool framework =
            directory.kind == vroom::IncludeKind::Framework ||
            directory.kind == vroom::IncludeKind::SystemFramework;
        add(text, {" ", directory.path,
                   framework ? " (framework directory)\n" : "\n"});
    }
}

void include_directories_print(const vroom::CompileJob &job,
                               common::Buffer &text)
{
    add(text, {"#include \"...\" search starts here:\n"});
    list_print(job.preprocessor.directories, SearchList::Quote, text);
    add(text, {"#include <...> search starts here:\n"});
    for (const SearchList list :
         {SearchList::User, SearchList::System, SearchList::Last}) {
        list_print(job.preprocessor.directories, list, text);
        list_print(job.system_directories, list, text);
    }
    add(text, {"End of search list.\n"});
}

} // namespace command::clang
