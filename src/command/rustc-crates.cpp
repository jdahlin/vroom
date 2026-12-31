/*
 * rustc-crates.cpp: the crates of a program, from their records
 * (command/rustc.h, crate-record.h).
 *
 *   the crate's --extern FILE -> its record -> the crates that it uses, ...
 *     -> RustExternal, each crate behind those it uses
 *     -> what all of them are linked with
 */
#include <algorithm>
#include <array>

#include "command/rustc.h"
#include "common/archive-reader.h"
#include "common/hash-table.h"
#include "gnu-linker-reading.h"
#include "text.h"

namespace command::rustc
{

using vroom::RustExternalKind;
using vroom::Severity;
using vroom::Status;

namespace
{

class Finder
{
  public:
    Finder(std::string_view the_directory, vroom::Storage &its_storage,
           vroom::Files &its_files, vroom::Diagnostics &its_diagnostics)
        : directory(the_directory), storage(its_storage), files(its_files),
          diagnostics(its_diagnostics)
    {
    }

    void program_add(const Crate &program, bool is_for_others);

    List<vroom::RustExternal> externals;
    List<std::string_view> link_words;
    /* the crates' files with their objects */
    List<std::string_view> objects;
    /* false: a crate has none, so that `objects` are not all */
    bool have_objects = true;
    Status status = Status::Ok;

  private:
    /* The crate in the file, with all it uses, unless it is there already.  Its
       name among them; empty: the file has none */
    std::string_view file_add(const CrateUse &use);
    /* ... in the files that `user` uses, each with that name as its path */
    void files_add(const Crate &user, List<CrateUse> &uses);
    void crate_add(const Crate &crate);
    void object_add(std::string_view path);
    /* that a crate knows those, and no others */
    void uses_say(std::string_view user,
                  common::VspanRange<const CrateUse> uses);
    std::string_view source_of(const Crate &crate);
    void refuse(std::initializer_list<std::string_view> message)
    {
        status =
            vroom::refuse(diagnostics, Status::Failed, "extern-crate", message);
    }
    void add(RustExternalKind kind, std::string_view crate,
             std::string_view value)
    {
        externals.push_back({.kind = kind, .crate = crate, .value = value});
    }

    std::string_view directory; /* the command's */
    vroom::Storage &storage;
    vroom::Files &files;
    vroom::Diagnostics &diagnostics;
    common::Owned<common::unordered_set<common::StringKey>> known; /* names */
};

} // namespace

static bool is_library_crate(std::string_view name)
{
    static constexpr auto all = std::to_array<std::string_view>(
        {"std", "core", "alloc", "proc_macro", "test"});
    return std::ranges::find(all, name) != all.end();
}

static bool is_name_letter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9');
}

/* a program of macros has no record, so its file names it */
static std::string_view macros_name(std::string_view path,
                                    vroom::Storage &storage)
{
    if (const size_t slash = path.find_last_of("/\\"); slash != path.npos)
        path = text_after(path, slash + 1);
    List<char> name;
    name.append_range(std::string_view("macros_"));
    name.append_range(path);
    for (char &c : name)
        if (!is_name_letter(c))
            c = '_';
    return storage.text_copy({name.data(), name.size()});
}

static bool is_macros_file(std::string_view path)
{
    return path.ends_with(".so") || path.ends_with(".dylib") ||
           path.ends_with(".dll");
}

/* its root, for a command in `directory` */
std::string_view Finder::source_of(const Crate &crate)
{
    if (crate.source.starts_with('/') || crate.source.contains(':') ||
        crate.directory == directory)
        return crate.source;
    return storage.text_join({crate.directory, "/", crate.source});
}

void Finder::crate_add(const Crate &crate)
{
    static constexpr auto editions =
        std::to_array<std::string_view>({"2015", "2018", "2021", "2024"});
    static constexpr auto switched =
        std::to_array<std::string_view>({"off", "on"});
    add(RustExternalKind::Path, crate.id, source_of(crate));
    add(RustExternalKind::Edition, crate.id,
        editions[static_cast<size_t>(crate.edition)]);
    add(RustExternalKind::Option, crate.id,
        storage.text_join({"--crate-name=", crate.name}));
    add(RustExternalKind::Option, crate.id,
        storage.text_join(
            {"-Cdebug-assertions=", switched[size_t{crate.debug_assertions}]}));
    add(RustExternalKind::Option, crate.id,
        storage.text_join(
            {"-Coverflow-checks=", switched[size_t{crate.overflow_checks}]}));
    for (const vroom::RustRemap &remap : crate.remaps) {
        std::string_view option = "--remap-path-prefix=";
        if (remap.kind == vroom::RustRemapKind::Scope)
            option = "--remap-path-scope=";
        add(RustExternalKind::Option, crate.id,
            storage.text_join({option, remap.value}));
    }
    for (const std::string_view condition : crate.conditions)
        add(RustExternalKind::Condition, crate.id, condition);
    for (const CrateVariable &variable : crate.variables)
        add(RustExternalKind::Variable, crate.id,
            storage.text_join({variable.name, "=", variable.value}));
}

/* An .rmeta has none: the .rlib beside it has, once that is written */
void Finder::object_add(std::string_view path)
{
    static constexpr std::string_view metadata = ".rmeta";
    if (path.ends_with(metadata))
        path = storage.text_join(
            {text_first(path, path.size() - metadata.size()), ".rlib"});
    Status reading = Status::Ok;
    vroom::Diagnostics unsaid;
    const std::optional<std::string_view> file =
        files.read(path, reading, unsaid);
    if (file && common::archive_format_detect(file->data(), file->size()) ==
                    common::VarchiveFormatRegular)
        objects.push_back(storage.text_copy(path));
    else
        have_objects = false;
}

std::string_view Finder::file_add(const CrateUse &use)
{
    if (is_macros_file(use.path)) {
        const std::string_view name = macros_name(use.path, storage);
        if (known
                .insert(common::string_key(name.data(),
                                           static_cast<uint32_t>(name.size())))
                .second)
            add(RustExternalKind::Path, name, use.path);
        return name;
    }
    const std::optional<std::string_view> text =
        files.read(use.path, status, diagnostics);
    Crate crate;
    if (status != Status::Ok)
        return {};
    if (!text) {
        refuse(
            {"extern location for ", use.name, " does not exist: ", use.path});
        return {};
    }
    if (!crate_record_read(*text, storage, crate)) {
        refuse({"`", use.path,
                "` was not made by this vrustc: it has no crate `", use.name,
                "`"});
        return {};
    }
    if (!known
             .insert(common::string_key(crate.id.data(),
                                        static_cast<uint32_t>(crate.id.size())))
             .second)
        return crate.id;
    List<CrateUse> uses;
    files_add(crate, uses);
    crate_add(crate);
    uses_say(crate.id, uses);
    link_words.append_range(crate.link_words);
    object_add(use.path);
    return crate.id;
}

void Finder::files_add(const Crate &user, List<CrateUse> &uses)
{
    for (const CrateUse &use : user.uses) {
        if (use.path.empty() && !is_library_crate(use.name))
            refuse({"can't find crate for `", use.name,
                    "`: --extern has to name its file"});
        if (use.path.empty())
            continue;
        const std::string_view name = file_add(use);
        if (!name.empty())
            uses.push_back({.name = use.name, .path = name});
    }
}

void Finder::uses_say(std::string_view user,
                      common::VspanRange<const CrateUse> uses)
{
    add(RustExternalKind::Use, user, "");
    for (const CrateUse &use : uses)
        add(RustExternalKind::Use, user,
            storage.text_join({use.name, "=", use.path}));
}

void Finder::program_add(const Crate &program, bool is_for_others)
{
    List<CrateUse> uses;
    files_add(program, uses);
    uses_say("crate", uses);
    add(RustExternalKind::Option, "crate",
        storage.text_join({"--crate-name=", program.name}));
    /* (its symbols are those that a program that uses it asks for) */
    if (is_for_others)
        add(RustExternalKind::Option, "crate",
            storage.text_join({"--crate-id=", program.id}));
    link_words.append_range(program.link_words);
}

/* the linker is told of the crates' libraries behind the program, which is what
   uses them */
static void link_finish(Command &command,
                        common::VspanRange<const std::string_view> words)
{
    vroom::Invocation &invocation = *command.parsed.invocation();
    const vroom::Target &target = invocation.toolchain.target;
    gnu_linker::Reading linker(command.parsed);
    linker.elf.eh_frame_header = true;
    linker.elf.hash = vroom::SymbolHash::Gnu;
    for (const std::string_view word : command.link_arguments)
        /* (vroom links itself) */
        if (!word.starts_with("-fuse-ld="))
            gnu_linker::word_read(linker, word);
    for (const std::string_view word : words)
        gnu_linker::word_read(linker, word);
    /* (Rust's own crate libc asks for it) */
    if (target.system == vroom::System::Linux)
        for (const std::string_view word : {"--as-needed", "-lm"})
            gnu_linker::word_read(linker, word);
    invocation.link.output = command.outputs.program;
    if (!linker.kind && target.system == vroom::System::Linux) {
        linker.kind = vroom::LinkOutput::PositionIndependentExecutable;
        if (command.links_statically)
            linker.kind =
                vroom::LinkOutput::StaticPositionIndependentExecutable;
        else if (invocation.codegen.relocation == vroom::Relocation::Static)
            linker.kind = vroom::LinkOutput::Executable;
    }
    gnu_linker::finish(linker, target);
}

Status crates_find(Command &command, vroom::Files &files,
                   vroom::Diagnostics &diagnostics)
{
    vroom::Invocation &invocation = *command.parsed.invocation();
    vroom::Storage &storage = invocation.storage;
    if (!command.is_compiled())
        return Status::Ok;
    /* (rustup's component is a directory of the toolchain's) */
    const std::string_view sysroot = command.library.sysroot;
    if (!command.library.is_left_out &&
        !files.exists(storage.text_join(
            {sysroot, "/lib/rustlib/src/rust/library/core/src/lib.rs"})))
        return vroom::refuse(
            diagnostics, Status::Failed, "library",
            {"can't find crate for `std`: the sources of Rust's library are "
             "not in `",
             sysroot,
             "/lib/rustlib/src/rust` (`rustup component add rust-src` "
             "puts them in a toolchain, which --sysroot=DIR names)"});
    Finder finder(invocation.directory, storage, files, diagnostics);
    finder.program_add(command.crate, command.makes_object());
    if (finder.status != Status::Ok)
        return finder.status;
    auto &source = *std::get_if<vroom::SourceInput>(&invocation.inputs[0]);
    std::get_if<vroom::RustOptions>(&source.language)->externals =
        storage.array_copy<vroom::RustExternal>(finder.externals);
    if (!command.library.object.empty() && finder.have_objects)
        std::get_if<vroom::RustOptions>(&source.language)->crate_objects =
            storage.array_copy<std::string_view>(finder.objects);
    if (invocation.action != vroom::Action::Link)
        return Status::Ok;
    link_finish(command, finder.link_words);
    if (command.parsed.diagnostics.has_error())
        return Status::Failed;
    return Status::Ok;
}

} // namespace command::rustc
