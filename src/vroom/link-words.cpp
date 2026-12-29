/* link-words.cpp: LinkJob to a linker's command line (link-words.h). */
#include "link-words.h"

#include "path.h"

#include <array>
#include <inttypes.h>
#include <stdio.h>

namespace vroom
{

namespace
{
struct Writer {
    Writer(const LinkJob &its_job,
           common::VspanRange<const std::string_view> names, Storage &its_text,
           LinkWords &its_words)
        : job(its_job), object_names(names), storage(its_text), to(its_words)
    {
    }

    void add(std::initializer_list<std::string_view> parts)
    {
        to.words.push_back(storage.text_join(parts).data());
    }
    void add_if(bool wanted, std::string_view word)
    {
        if (wanted)
            add({word});
    }
    /* `word` and its value, when there is one */
    void value(std::string_view word, std::string_view text)
    {
        if (!text.empty())
            add({word, text});
    }
    void values(std::string_view word,
                common::VspanRange<const std::string_view> texts)
    {
        for (const std::string_view text : texts)
            add({word, text});
    }
    /* for a word whose value is the next one */
    void pair(std::string_view word, std::string_view text)
    {
        if (text.empty())
            return;
        add({word});
        add({text});
    }
    void number(std::string_view word, uint64_t value)
    {
        std::array<char, 24> digits{};
        snprintf(digits.data(), digits.size(), "%" PRIu64, value);
        add({word, digits.data()});
    }
    void directories(std::string_view word)
    {
        values(word, job.options.library_directories);
        values(word, job.system_library_directories);
    }

    const LinkJob &job;
    common::VspanRange<const std::string_view> object_names;
    Storage &storage;
    LinkWords &to;
    std::string_view missing; /* what cannot be said */
};
} // namespace

static bool is_static(LinkOutput kind)
{
    return kind == LinkOutput::StaticExecutable ||
           kind == LinkOutput::StaticPositionIndependentExecutable;
}

/* ---- the inputs of GNU ld's kind of linker ---- */

/* null: a file or a library */
static const char *state_word(LinkInputKind kind)
{
    switch (kind) {
    case LinkInputKind::GroupBegin:
        return "--start-group";
    case LinkInputKind::GroupEnd:
        return "--end-group";
    case LinkInputKind::WholeArchiveOn:
        return "--whole-archive";
    case LinkInputKind::WholeArchiveOff:
        return "--no-whole-archive";
    case LinkInputKind::AsNeededOn:
        return "--as-needed";
    case LinkInputKind::AsNeededOff:
        return "--no-as-needed";
    case LinkInputKind::PreferStatic:
        return "-Bstatic";
    case LinkInputKind::PreferShared:
        return "-Bdynamic";
    case LinkInputKind::File:
    case LinkInputKind::Library:
        break;
    }
    return nullptr;
}

/* a name that no linker takes for an option */
static void file_add(Writer &writer, std::string_view path)
{
    writer.add({path.starts_with('-') ? "./" : "", path});
}

static void gnu_inputs(Writer &writer)
{
    for (uint32_t i = 0; i < writer.job.inputs.size(); i++) {
        const auto *input = std::get_if<LinkInput>(&writer.job.inputs[i]);
        if (!input)
            file_add(writer, writer.object_names[i]);
        else if (const char *word = state_word(input->kind))
            writer.add({word});
        else if (input->kind == LinkInputKind::Library)
            writer.add({"-l", input->text});
        else
            file_add(writer, input->text);
    }
}

/* what GNU ld's kind of linker says alike for every format */
static void gnu_common(Writer &writer)
{
    const LinkOptions &options = writer.job.options;
    writer.add_if(options.collect_garbage == true, "--gc-sections");
    writer.add_if(options.collect_garbage == false, "--no-gc-sections");
    writer.add_if(options.warnings_are_errors, "--fatal-warnings");
    writer.add_if(options.stripped == Stripped::AllSymbols, "--strip-all");
    writer.add_if(options.stripped == Stripped::DebugInfo, "--strip-debug");
    writer.pair("-e", options.entry);
}

/* ---- ELF ---- */

static void elf_kind(Writer &writer, const ElfLinkOptions &elf)
{
    const LinkJob &job = writer.job;
    switch (job.options.kind) {
    case LinkOutput::Executable:
        writer.add({"-no-pie"});
        break;
    case LinkOutput::PositionIndependentExecutable:
        writer.add({"-pie"});
        break;
    case LinkOutput::StaticExecutable:
        writer.add({"-static"});
        break;
    case LinkOutput::StaticPositionIndependentExecutable:
        writer.missing = "linking a static position-independent executable";
        break;
    case LinkOutput::SharedLibrary:
        writer.add({"-shared"});
        /* (without a script it would have no .dynsym, and nothing could load
           it) */
        if (job.target.architecture == Architecture::A64 &&
            elf.linker_script.empty())
            writer.missing = "linking a shared library for arm64 Linux";
        break;
    case LinkOutput::Relocatable:
        writer.add({"-r"});
        break;
    }
}

static void elf_layout(Writer &writer, const ElfLinkOptions &elf)
{
    switch (elf.orphan_sections) {
    case OrphanSections::Place:
        break;
    case OrphanSections::Warn:
        writer.add({"--orphan-handling=warn"});
        break;
    case OrphanSections::Refuse:
        writer.add({"--orphan-handling=error"});
        break;
    }
    writer.add_if(elf.eh_frame_header, "--eh-frame-hdr");
    writer.add_if(!elf.relocated_read_only, "-znorelro");
    writer.add_if(elf.bound_at_start, "-znow");
    writer.add_if(elf.text_relocations, "-znotext");
    writer.add_if(!elf.dynamic_relocations_applied,
                  "--no-apply-dynamic-relocs");
    writer.add_if(elf.position_independent_veneers, "--pic-veneer");
    writer.add_if(elf.pages_unaligned, "-n");
    if (elf.page_size)
        writer.number("-zmax-page-size=", elf.page_size);
    if (elf.executable_stack)
        writer.missing = "an executable stack (-z execstack)";
}

static void elf_words(Writer &writer, const ElfLinkOptions &elf)
{
    const LinkJob &job = writer.job;
    const LinkOptions &options = job.options;
    writer.add({"ld.vlink"});
    writer.add({"-m"});
    writer.add({job.target.architecture == Architecture::X64 ? "elf_x86_64"
                                                             : "aarch64linux"});
    elf_kind(writer, elf);
    elf_layout(writer, elf);
    gnu_common(writer);
    writer.pair("-o", options.output);
    writer.value("--sysroot=", options.sysroot);
    writer.value("-Map=", options.map);
    writer.value("-soname=", elf.soname);
    writer.values("-rpath=", options.run_directories);
    writer.add_if(elf.run_path_is_old, "--disable-new-dtags");
    if (!elf.interpreted)
        writer.add({"--no-dynamic-linker"});
    else
        writer.value("--dynamic-linker=", elf.dynamic_linker.empty()
                                              ? job.dynamic_linker
                                              : elf.dynamic_linker);
    writer.values("--version-script=", elf.version_scripts);
    writer.values("--dynamic-list=", elf.dynamic_lists);
    writer.values("--export-dynamic-symbol=", elf.dynamic_symbols);
    writer.value("--script=", elf.linker_script);
    writer.value("--build-id=", elf.build_id);
    writer.value("--vroom-comment=", elf.comment);
    writer.add_if(elf.export_dynamic, "--export-dynamic");
    writer.add_if(elf.symbolic == SymbolicBinding::All, "-Bsymbolic");
    writer.add_if(elf.symbolic == SymbolicBinding::Functions,
                  "-Bsymbolic-functions");
    writer.add_if(elf.undefined_refused, "--no-undefined");
    writer.add_if(elf.stubs, "--vroom-stubs");
    writer.add_if(options.local_symbols == LocalSymbols::Named, "-X");
    writer.add_if(options.local_symbols == LocalSymbols::None, "-x");
    writer.add_if(options.garbage_listed, "--print-gc-sections");
    writer.add_if(!options.relaxes, "--no-relax");
    writer.add_if(options.written_despite_errors, "--noinhibit-exec");
    writer.number("--error-limit=", options.error_limit);
    if (!options.required_symbols.empty())
        writer.missing = "looking for a symbol that no input uses (-u)";
    /* (vlink has -L's meaning for the -l behind it alone) */
    writer.directories("-L");
    gnu_inputs(writer);
}

/* ---- Windows ---- */

static void mingw_words(Writer &writer, const PeLinkOptions &pe)
{
    const LinkOptions &options = writer.job.options;
    writer.add({"vlink"});
    writer.add({"-m"});
    writer.add({"i386pep"});
    writer.add_if(options.kind == LinkOutput::SharedLibrary, "--shared");
    writer.add({is_static(options.kind) ? "-Bstatic" : "-Bdynamic"});
    if (pe.console)
        writer.add(
            {*pe.console ? "--subsystem=console" : "--subsystem=windows"});
    gnu_common(writer);
    writer.pair("-o", options.output);
    writer.value("--sysroot=", options.sysroot);
    writer.value("-Map=", options.map);
    writer.value("--out-implib=", pe.import_library);
    writer.values("--undefined=", options.required_symbols);
    writer.directories("-L");
    gnu_inputs(writer);
}

static void msvc_words(Writer &writer, const PeLinkOptions &pe)
{
    const LinkJob &job = writer.job;
    const LinkOptions &options = job.options;
    writer.add({"link"});
    writer.add(
        {"/nologo"}); /* (which tells the linker whose words these are) */
    writer.add({"/machine:x64"});
    writer.value("/out:", options.output);
    writer.add_if(options.kind == LinkOutput::SharedLibrary, "/dll");
    if (pe.console)
        writer.add({*pe.console ? "/subsystem:console" : "/subsystem:windows"});
    writer.value("/entry:", options.entry);
    writer.value("/implib:", pe.import_library);
    writer.value("/map:", options.map);
    writer.values("/include:", options.required_symbols);
    writer.add_if(options.collect_garbage == true, "/opt:ref");
    writer.add_if(options.collect_garbage == false, "/opt:noref");
    writer.directories("/libpath:");
    for (uint32_t i = 0; i < job.inputs.size(); i++) {
        const auto *input = std::get_if<LinkInput>(&job.inputs[i]);
        if (!input)
            file_add(writer, writer.object_names[i]);
        else if (input->kind == LinkInputKind::Library)
            writer.add(
                {input->text, input->text.ends_with(".lib") ? "" : ".lib"});
        else if (input->kind == LinkInputKind::File)
            file_add(writer, input->text);
        else if (input->kind == LinkInputKind::WholeArchiveOn ||
                 input->kind == LinkInputKind::WholeArchiveOff)
            writer.add({state_word(input->kind)});
        /* (the others change nothing: every library is read until none adds) */
    }
}

/* ---- WebAssembly ---- */

static void wasm_words(Writer &writer, const WasmLinkOptions &wasm)
{
    const LinkJob &job = writer.job;
    const LinkOptions &options = job.options;
    writer.add({"wasm-ld"});
    writer.add({"-m"});
    writer.add({job.target.architecture == Architecture::Wasm64 ? "wasm64"
                                                                : "wasm32"});
    writer.add_if(options.kind == LinkOutput::SharedLibrary, "-shared");
    writer.add_if(options.kind == LinkOutput::PositionIndependentExecutable,
                  "-pie");
    writer.add_if(options.runtime.threads, "--shared-memory");
    writer.add_if(!wasm.has_entry, "--no-entry");
    if (options.kind == LinkOutput::Relocatable)
        writer.missing = "linking to a WebAssembly object (-r)";
    if (!options.map.empty())
        writer.missing = "a link map for WebAssembly";
    gnu_common(writer);
    writer.values("--export=", wasm.exports);
    writer.values("--undefined=", options.required_symbols);
    writer.values("-rpath=", options.run_directories);
    writer.pair("-o", options.output);
    writer.directories("-L");
    gnu_inputs(writer);
}

/* ---- macOS ---- */

/* a dynamic library's name as it is anywhere: the linker reads one relative to
   the process */
static void mach_file_add(Writer &writer, std::string_view path)
{
    const std::string_view directory = writer.job.place.directory;
    const bool is_library = path.ends_with(".dylib") || path.ends_with(".tbd");
    if (is_library && !path_is_whole(path) && !directory.empty())
        writer.add({directory, "/", path});
    else
        file_add(writer, path);
}

static void mach_words(Writer &writer, const MachLinkOptions &mach)
{
    const LinkJob &job = writer.job;
    const LinkOptions &options = job.options;
    writer.add({"ld.vlink"});
    writer.pair("-arch", "arm64");
    writer.pair("-syslibroot", options.sysroot);
    if (options.kind == LinkOutput::SharedLibrary)
        writer.add({mach.bundle ? "-bundle" : "-dylib"});
    writer.pair("-install_name", mach.install_name);
    writer.add_if(options.stripped != Stripped::Nothing, "-S");
    if (options.kind == LinkOutput::Relocatable)
        writer.missing = "linking to a Mach-O object (-r)";
    if (!options.entry.empty())
        writer.missing = "another entry point than main for macOS";
    if (!options.required_symbols.empty())
        writer.missing = "looking for a symbol that no input uses (-u)";
    if (!options.map.empty())
        writer.missing = "a link map for macOS";
    writer.pair("-o", options.output);
    for (const std::string_view directory : options.run_directories)
        writer.pair("-rpath", directory);
    for (const auto list :
         {options.library_directories, job.system_library_directories})
        for (const std::string_view directory : list)
            writer.add({"-L",
                        path_is_whole(directory) ? "" : job.place.directory,
                        path_is_whole(directory) ? "" : "/", directory});
    for (uint32_t i = 0; i < job.inputs.size(); i++) {
        const auto *input = std::get_if<LinkInput>(&job.inputs[i]);
        if (!input)
            file_add(writer, writer.object_names[i]);
        else if (input->kind == LinkInputKind::Library)
            writer.add({"-l", input->text});
        else if (input->kind == LinkInputKind::File)
            mach_file_add(writer, input->text);
        else if (input->kind == LinkInputKind::WholeArchiveOn)
            writer.missing = "whole archives for macOS";
    }
}

/* ---- which ---- */

Status link_words_make(const LinkJob &job,
                       common::VspanRange<const std::string_view> object_names,
                       uint32_t threads, Storage &storage, LinkWords &to,
                       Diagnostics &diagnostics)
{
    Writer writer(job, object_names, storage, to);
    const LinkFormat &format = job.options.format;
    if (const auto *elf = std::get_if<ElfLinkOptions>(&format)) {
        to.format = ld::LinkFormat::Elf;
        elf_words(writer, *elf);
        if (threads)
            writer.number("--threads=", threads);
    } else if (const auto *mach = std::get_if<MachLinkOptions>(&format)) {
        to.format = ld::LinkFormat::MachO;
        mach_words(writer, *mach);
    } else if (const auto *pe = std::get_if<PeLinkOptions>(&format)) {
        to.format = ld::LinkFormat::Pe;
        if (!job.options.run_directories.empty())
            writer.missing = "a path to look for libraries in, for Windows";
        if (job.options.kind == LinkOutput::Relocatable)
            writer.missing = "linking to a Windows object (-r)";
        if (job.target.abi == Abi::Microsoft)
            msvc_words(writer, *pe);
        else
            mingw_words(writer, *pe);
    } else if (const auto *wasm = std::get_if<WasmLinkOptions>(&format)) {
        to.format = ld::LinkFormat::Wasm;
        wasm_words(writer, *wasm);
    }
    to.words.push_back(nullptr);
    if (writer.missing.empty())
        return Status::Ok;
    return unimplemented(diagnostics, writer.missing);
}

} // namespace vroom
