/*
 * clang-answers.cpp: what clang says about its toolchain, in its words.
 *
 * CMake, Meson and libtool read these texts, so they are clang's to the letter.
 */
#include <array>
#include <initializer_list>
#include <optional>

#include "clang-explain-pages.h"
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

void file_path_print(const vroom::Toolchain &toolchain, std::string_view name,
                     vroom::Files &files, common::Buffer &text)
{
    vroom::Storage storage;
    for (const auto &directories :
         {toolchain.prefixes, common::VspanRange<const std::string_view>(
                                  toolchain.library_directories)})
        for (const std::string_view directory : directories) {
            const std::string_view path =
                storage.text_join({directory, "/", name});
            if (files.exists(path)) {
                add(text, {path, "\n"});
                return;
            }
        }
    add(text, {name, "\n"});
}

void runtime_directory_print(const vroom::ToolchainRequest &toolchain,
                             std::string_view triple, vroom::Files &files,
                             common::Buffer &text)
{
    vroom::Storage storage;
    const std::string_view above =
        storage.text_join({toolchain.resource_directory, "/lib/"});
    const std::string_view own = storage.text_join({above, triple});
    std::string_view system = "linux";
    if (toolchain.target.system == vroom::System::Darwin)
        system = "darwin";
    else if (toolchain.target.system == vroom::System::Windows)
        system = "windows";
    else if (toolchain.target.system != vroom::System::Linux)
        system = triple;
    if (files.exists(own))
        add(text, {own, "\n"});
    else
        add(text, {above, system, "\n"});
}

vroom::Status inputs_check(const vroom::Invocation &invocation,
                           vroom::Files &files, vroom::Diagnostics &diagnostics)
{
    vroom::Status status = vroom::Status::Ok;
    for (const vroom::Input &input : invocation.inputs) {
        std::string_view path;
        if (const auto *source = std::get_if<vroom::SourceInput>(&input))
            path = source->path;
        else if (const auto *linked = std::get_if<vroom::LinkInput>(&input);
                 linked && linked->kind == vroom::LinkInputKind::File)
            path = linked->text;
        if (path.empty() || path == "-" || files.exists(path))
            continue;
        status = vroom::refuse(diagnostics, vroom::Status::Failed,
                               "err_drv_no_such_file",
                               {"no such file or directory: '", path, "'"});
    }
    return status;
}

/* the precompiled header of v++'s beside `header`; or empty */
static std::string_view precompiled_beside(std::string_view header,
                                           vroom::Files &files,
                                           vroom::Storage &storage)
{
    for (const std::string_view suffix :
         std::to_array<std::string_view>({".pch", ".gch"})) {
        const std::string_view path = storage.text_join({header, suffix});
        if (!files.exists(path))
            continue;
        /* (a directory of them cannot be read, and is none) */
        vroom::Status status = vroom::Status::Ok;
        vroom::Diagnostics unread;
        const std::optional<std::string_view> text =
            files.read(path, status, unread);
        if (text && text->starts_with(vroom::precompiled_header_line))
            return path;
    }
    return {};
}

void precompiled_header_find(ParsedCommand &command, vroom::Files &files,
                             vroom::Diagnostics &diagnostics)
{
    vroom::Invocation &invocation = *command.invocation();
    vroom::PreprocessorOptions &options = invocation.preprocessor;
    if (!options.precompiled.path.empty() || options.precompiled.replaced)
        return;
    bool is_first = true;
    for (const std::string_view header : command.first_headers) {
        const std::string_view path =
            precompiled_beside(header, files, invocation.storage);
        if (!path.empty() && is_first) {
            options.precompiled.path = path;
        } else if (!path.empty() && !invocation.diagnostics.warnings_off) {
            diagnostics.add({.severity = vroom::Severity::Warning,
                             .id = "warn_drv_pch_not_first_include",
                             .message = invocation.storage.text_join(
                                 {"precompiled header '", path,
                                  "' was ignored because '-include ", header,
                                  "' is not first '-include'"})});
        }
        is_first = false;
    }
    if (options.precompiled.path.empty())
        return;
    /* (by its text's place: one behind -Xclang may have the same) */
    common::Owned<common::vector<vroom::MacroAction>> actions;
    for (const vroom::MacroAction &action : options.actions)
        if (action.text.data() != command.first_headers[0].data())
            actions.push_back(action);
    options.actions =
        invocation.storage.array_copy<vroom::MacroAction>(actions);
}

/* ---- a link as ld's command ---- */

/* a word of a command, in quotes where a shell would split it */
static void word_add(common::Buffer &text, std::string_view word)
{
    const bool is_plain = word.find_first_of(" \t\"'\\$") == word.npos;
    if (is_plain) {
        add(text, {" ", word});
        return;
    }
    add(text, {" \""});
    for (const char c : word) {
        if (c == '"' || c == '\\' || c == '$')
            add(text, {"\\"});
        add(text, {{&c, 1}});
    }
    add(text, {"\""});
}

static std::string_view kind_option(vroom::LinkOutput kind)
{
    switch (kind) {
    case vroom::LinkOutput::Executable:
        break;
    case vroom::LinkOutput::PositionIndependentExecutable:
        return "-pie";
    case vroom::LinkOutput::StaticExecutable:
    case vroom::LinkOutput::StaticPositionIndependentExecutable:
        return "-static";
    case vroom::LinkOutput::SharedLibrary:
        return "-shared";
    case vroom::LinkOutput::Relocatable:
        return "-r";
    }
    return {};
}

static std::string_view state_option(vroom::LinkInputKind kind)
{
    switch (kind) {
    case vroom::LinkInputKind::File:
    case vroom::LinkInputKind::Library:
    case vroom::LinkInputKind::Framework:
        break;
    case vroom::LinkInputKind::GroupBegin:
        return "--start-group";
    case vroom::LinkInputKind::GroupEnd:
        return "--end-group";
    case vroom::LinkInputKind::WholeArchiveOn:
        return "--whole-archive";
    case vroom::LinkInputKind::WholeArchiveOff:
        return "--no-whole-archive";
    case vroom::LinkInputKind::AsNeededOn:
        return "--as-needed";
    case vroom::LinkInputKind::AsNeededOff:
        return "--no-as-needed";
    case vroom::LinkInputKind::PreferStatic:
        return "-Bstatic";
    case vroom::LinkInputKind::PreferShared:
        return "-Bdynamic";
    case vroom::LinkInputKind::DataOn:
        return "--format=binary";
    case vroom::LinkInputKind::DataOff:
        return "--format=elf";
    }
    return {};
}

static void linked_input_print(const vroom::Plan &plan,
                               const vroom::PlannedLinkInput &input,
                               vroom::Storage &storage, common::Buffer &text)
{
    if (const auto *compiled = std::get_if<vroom::CompiledInput>(&input)) {
        /* (which no file has: named as its source's object would be) */
        const std::string_view source =
            plan.compiles[compiled->compile].source.path;
        word_add(text, storage.text_join({source, ".o"}));
        return;
    }
    /* (std::get can throw, and libc++'s way to is not linked everywhere) */
    const auto *linked = std::get_if<vroom::LinkInput>(&input);
    if (!linked)
        return;
    if (linked->kind == vroom::LinkInputKind::File)
        word_add(text, linked->text);
    else if (linked->kind == vroom::LinkInputKind::Framework) {
        word_add(text, "-framework");
        word_add(text, linked->text);
    } else if (linked->kind == vroom::LinkInputKind::Library)
        word_add(text, storage.text_join({"-l", linked->text}));
    else
        word_add(text, state_option(linked->kind));
}

void link_print(const vroom::Plan &plan, common::Buffer &text)
{
    if (!plan.link)
        return;
    const vroom::LinkJob &job = *plan.link;
    vroom::Storage storage;
    add(text, {" ld.vlink"});
    if (const std::string_view kind = kind_option(job.options.kind);
        !kind.empty())
        word_add(text, kind);
    if (const auto *elf =
            std::get_if<vroom::ElfLinkOptions>(&job.options.format)) {
        if (!elf->soname.empty()) {
            word_add(text, "-soname");
            word_add(text, elf->soname);
        }
        const std::string_view starts = elf->dynamic_linker.empty()
                                            ? job.dynamic_linker
                                            : elf->dynamic_linker;
        if (elf->interpreted && !starts.empty()) {
            word_add(text, "-dynamic-linker");
            word_add(text, starts);
        }
    }
    if (const auto *wasm =
            std::get_if<vroom::WasmLinkOptions>(&job.options.format)) {
        word_add(text, "-m");
        word_add(text, job.target.architecture == vroom::Architecture::Wasm64
                           ? "wasm64"
                           : "wasm32");
        if (!wasm->has_entry)
            word_add(text, "--no-entry");
        for (const std::string_view name : wasm->exports)
            word_add(text, storage.text_join({"--export=", name}));
        for (const std::string_view name : wasm->optional_exports)
            word_add(text, storage.text_join({"--export-if-defined=", name}));
    }
    if (job.options.stripped == vroom::Stripped::AllSymbols)
        word_add(text, "--strip-all");
    else if (job.options.stripped == vroom::Stripped::DebugInfo)
        word_add(text, "--strip-debug");
    word_add(text, "-o");
    word_add(text, job.options.output);
    for (const std::string_view directory : job.options.run_directories) {
        word_add(text, "-rpath");
        word_add(text, directory);
    }
    for (const std::string_view directory : job.options.library_directories)
        word_add(text, storage.text_join({"-L", directory}));
    for (const std::string_view directory : job.system_library_directories)
        word_add(text, storage.text_join({"-L", directory}));
    for (const vroom::PlannedLinkInput &input : job.inputs)
        linked_input_print(plan, input, storage, text);
    add(text, {"\n"});
}

/* the lists a search goes through, one after the other */
enum class SearchList : uint8_t { Quote, User, System, Cxx, PlainC, Last };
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
    case vroom::IncludeKind::SystemCxx:
        return SearchList::Cxx;
    case vroom::IncludeKind::SystemPlainC:
        return SearchList::PlainC;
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
    const bool is_cxx =
        std::holds_alternative<vroom::CxxOptions>(job.source.language);
    add(text, {"#include \"...\" search starts here:\n"});
    list_print(job.preprocessor.directories, SearchList::Quote, text);
    add(text, {"#include <...> search starts here:\n"});
    for (const SearchList list :
         {SearchList::User, SearchList::System, SearchList::Last}) {
        list_print(job.preprocessor.directories, list, text);
        if (list == SearchList::System)
            list_print(job.preprocessor.directories,
                       is_cxx ? SearchList::Cxx : SearchList::PlainC, text);
        list_print(job.system_directories, list, text);
    }
    add(text, {"End of search list.\n"});
}

bool explanation_print(std::string_view id, common::Buffer &text)
{
    if (id.starts_with('[')) /* as -fdiagnostics-show-id has it */
        id.remove_prefix(1);
    if (id.ends_with(']'))
        id.remove_suffix(1);
    for (const ExplainPage &page : explain_pages) {
        if (id.empty())
            add(text, {page.id, "\n"});
        else if (id == page.id)
            add(text, {page.text});
    }
    return text.n > 0;
}

void targets_print(common::Buffer &text)
{
    add(text, {"\n  Registered Targets:\n"
               "    aarch64 - AArch64 (little endian)\n"
               "    wasm32  - WebAssembly 32-bit\n"
               "    wasm64  - WebAssembly 64-bit\n"
               "    x86-64  - 64-bit X86: EM64T and AMD64\n"});
}

} // namespace command::clang
