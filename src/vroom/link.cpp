/*
 * link.cpp: a link job run by its format's linker (link.h).
 *
 *   inputs_name -> request_make -> ld::link -> messages, dependencies
 *
 * An ELF or a PE link waits for the one of its format that is running: their
 * linkers keep state of the process.
 */
#include "link.h"

#include <algorithm>
#include <array>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "common/digest.h"
#include "common/hash-table.h"
#include "diagnostic-collect.h"
#include "job-boundary.h"
#include "ld/ld.h"
#include "ld/link-host.h"
#include "path.h"
#include "port/path.h"
#include "port/sync.h"
#include "vroom/link-time.h"

namespace vroom
{

/* ---- what is read ---- */

namespace
{
/* the files a link asks for, from any of its threads, each once */
class Recorder
{
  public:
    explicit Recorder(Dependencies &its_found) : found(its_found)
    {
    }

    static void seen(void *context, const char *path, const uint8_t *bytes,
                     size_t size)
    {
        static_cast<Recorder *>(context)->add(path, bytes, size);
    }

    /* (threads read in any order) */
    void sort()
    {
        std::sort(found.read.begin(), found.read.end(), is_before);
        std::sort(found.absent.begin(), found.absent.end(), path_is_before);
    }

  private:
    static bool path_is_before(std::string_view a, std::string_view b)
    {
        return a < b;
    }
    static bool is_before(const FileRead &a, const FileRead &b)
    {
        return a.path < b.path;
    }

    void add(std::string_view path, const uint8_t *bytes, size_t size)
    {
        uint32_t place = 0;
        {
            const port::Lock lock(mutex);
            const auto length = static_cast<uint32_t>(path.size());
            if (met.contains(common::string_key(path.data(), length)))
                return;
            const std::string_view kept = found.storage.text_copy(path);
            met.insert(common::string_key(kept.data(), length));
            if (!bytes) {
                found.absent.push_back(kept);
                return;
            }
            place = found.read.size();
            found.read.push_back({.path = kept});
        }
        /* outside of the lock: it can be a gigabyte */
        const uint64_t digest = common::digest_xxh3(bytes, size);
        const port::Lock lock(mutex);
        found.read[place].digest = digest;
    }

    Dependencies &found;
    port::Mutex mutex = PORT_MUTEX_INIT;
    common::Owned<common::unordered_set<common::StringKey>> met;
};

/* a stream to a scratch file */
struct ScratchStream {
    ScratchStream() = default;
    ScratchStream(const ScratchStream &) = delete;
    ScratchStream &operator=(const ScratchStream &) = delete;
    ~ScratchStream()
    {
        close();
    }
    bool open()
    {
        if (!file.open())
            return false;
        stream = fopen(file.name(), "w");
        return stream;
    }
    void close()
    {
        if (stream)
            fclose(stream);
        stream = nullptr;
    }
    /* what was written, in `to` */
    bool finish(ScratchFile &to)
    {
        close();
        to = std::move(file);
        return to.map();
    }

    ScratchFile file;
    FILE *stream = nullptr;
};

struct Link {
    const LinkJob &job;
    ld::LinkRequest request;
    port::Dir directory = port::CURRENT_DIR;
    MessageCollector messages{"linker"};
    LastWords last_words;
    ScratchStream listing; /* open when something goes there */
    ld::LinkHost host;
    int status = 1;

    explicit Link(const LinkJob &its_job) : job(its_job)
    {
    }
    Link(const Link &) = delete;
    Link &operator=(const Link &) = delete;
    ~Link()
    {
        host.given.release();
    }
};
} // namespace

/* ---- the inputs ---- */

static bool given_add(Link &link, std::string_view path,
                      const ld::GivenInput &input)
{
    return link.host.given
        .try_emplace(
            common::string_key(path.data(), static_cast<uint32_t>(path.size())),
            input)
        .second;
}

static common::VspanRange<const uint8_t> bytes_of(std::string_view text)
{
    /* (null bytes are a file that is not there) */
    const void *bytes = text.data() ? text.data() : "";
    const auto *begin = static_cast<const uint8_t *>(bytes);
    return {begin, begin + text.size()};
}

/* whether an input is called `name`, which is then no name for an object */
static bool is_input(const LinkJob &job, std::string_view name)
{
    for (const PlannedLinkInput &input : job.inputs)
        if (const auto *file = std::get_if<LinkInput>(&input);
            file && file->kind == LinkInputKind::File && file->text == name)
            return true;
    return false;
}

/* what is in memory, by the name that the words will have */
static void inputs_name(Link &link,
                        common::VspanRange<const LinkObject> objects,
                        Storage &storage, List<std::string_view> &names)
{
    const LinkJob &job = link.job;
    for (uint32_t i = 0; i < job.inputs.size(); i++) {
        const auto *file = std::get_if<LinkInput>(&job.inputs[i]);
        std::string_view name = file ? file->text : std::string_view();
        if (i < objects.size() && objects[i]) {
            const ObjectInput &object = *objects[i];
            static constexpr uint8_t nothing = 0;
            const ld::GivenInput input = {.bytes = object.contents.begin()
                                                       ? object.contents.begin()
                                                       : &nothing,
                                          .size = object.contents.size(),
                                          .is_file = file != nullptr};
            if (file) {
                given_add(link, name, input);
            } else {
                name = storage.text_copy(object.name);
                std::array<char, 16> number{};
                for (uint32_t n = 2; name.empty() || is_input(job, name) ||
                                     !given_add(link, name, input);
                     n++) {
                    snprintf(number.data(), number.size(), "%u", n);
                    name = storage.text_join(
                        {object.name.empty() ? "object" : object.name, " (",
                         number.data(), ")"});
                }
            }
        }
        names.push_back(name);
    }
    for (const GivenFile &file : job.place.given_files) {
        const auto bytes = bytes_of(file.content);
        given_add(link, storage.text_copy(file.path),
                  {.bytes = bytes.begin(), .size = bytes.size()});
    }
}

/* ---- the request ---- */

/* what the job asks for and its format's linker cannot do; empty: nothing */
static std::string_view missing_of(const LinkJob &job)
{
    const LinkOptions &options = job.options;
    const bool is_relocatable = options.kind == LinkOutput::Relocatable;
    if (const auto *elf = std::get_if<ElfLinkOptions>(&options.format)) {
        if (options.kind == LinkOutput::StaticPositionIndependentExecutable)
            return "linking a static position-independent executable";
        /* (without a script it would have no .dynsym, and nothing could load
           it) */
        if (options.kind == LinkOutput::SharedLibrary &&
            job.target.architecture == Architecture::A64 &&
            elf->linker_script.empty())
            return "linking a shared library for arm64 Linux";
        if (elf->executable_stack)
            return "an executable stack (-z execstack)";
        if (!options.required_symbols.empty())
            return "looking for a symbol that no input uses (-u)";
    } else if (std::holds_alternative<MachLinkOptions>(options.format)) {
        if (is_relocatable)
            return "linking to a Mach-O object (-r)";
        if (!options.entry.empty())
            return "another entry point than main for macOS";
        if (!options.required_symbols.empty())
            return "looking for a symbol that no input uses (-u)";
        if (!options.map.empty())
            return "a link map for macOS";
        for (const PlannedLinkInput &input : job.inputs)
            if (const auto *given = std::get_if<LinkInput>(&input);
                given && given->kind == LinkInputKind::WholeArchiveOn)
                return "whole archives for macOS";
    } else if (std::holds_alternative<PeLinkOptions>(options.format)) {
        if (is_relocatable)
            return "linking to a Windows object (-r)";
        if (!options.run_directories.empty())
            return "a path to look for libraries in, for Windows";
    } else {
        if (is_relocatable)
            return "linking to a WebAssembly object (-r)";
        if (!options.map.empty())
            return "a link map for WebAssembly";
    }
    return {};
}

/* macOS's linker opens libraries where the process is, not the job: they get
   their place in full */
static void places_complete(const LinkJob &job, Storage &storage,
                            List<LinkInput> &inputs, ld::LinkRequest &request)
{
    const std::string_view directory = job.place.directory;
    for (LinkInput &input : inputs)
        if (input.kind == LinkInputKind::File &&
            (input.text.ends_with(".dylib") || input.text.ends_with(".tbd")))
            input.text = path_in(directory, input.text, storage);
    for (auto *list : {&request.options.library_directories,
                       &request.system_library_directories}) {
        List<std::string_view> whole;
        for (const std::string_view path : *list)
            whole.push_back(path_in(directory, path, storage));
        *list = storage.array_copy<std::string_view>(whole);
    }
    auto *mach = std::get_if<MachLinkOptions>(&request.options.format);
    if (!mach)
        return;
    if (!mach->bundle_loader.empty())
        mach->bundle_loader = path_in(directory, mach->bundle_loader, storage);
    for (auto *list :
         {&mach->framework_directories, &mach->exported_symbol_lists,
          &mach->hidden_symbol_lists}) {
        List<std::string_view> whole;
        for (const std::string_view path : *list)
            whole.push_back(path_in(directory, path, storage));
        *list = storage.array_copy<std::string_view>(whole);
    }
}

/* `names`: by input, what an object in memory is called */
static void request_make(const LinkJob &job,
                         const List<std::string_view> &names, uint32_t threads,
                         Storage &storage, ld::LinkRequest &request)
{
    request = {.options = job.options,
               .system_library_directories = job.system_library_directories,
               .dynamic_linker = job.dynamic_linker,
               .is_microsoft = job.target.abi == Abi::Microsoft,
               .is_64 = job.target.architecture != Architecture::Wasm32,
               .is_arm = job.target.architecture == Architecture::A64,
               .threads = threads};
    List<LinkInput> inputs;
    for (uint32_t i = 0; i < job.inputs.size(); i++) {
        const auto *given = std::get_if<LinkInput>(&job.inputs[i]);
        inputs.push_back(given ? *given : LinkInput{.text = names[i]});
    }
    if (std::holds_alternative<MachLinkOptions>(job.options.format))
        places_complete(job, storage, inputs, request);
    request.inputs = storage.array_copy<LinkInput>(inputs);
}

/* ---- the run ---- */

static void linker_enter(void *context)
{
    auto *link = static_cast<Link *>(context);
    link->status = ld::link(link->request, link->directory,
                            link->listing.stream, link->host);
}

/* whether a file that the job names could not be found: no wrong program */
static bool lacks_input(const Link &link, const Dependencies &found)
{
    for (const std::string_view path : found.absent)
        if (is_input(link.job, path))
            return true;
    return false;
}

static Status stages_run(Link &link,
                         common::VspanRange<const LinkObject> objects,
                         uint32_t threads, LinkResult &result,
                         bool &shared_is_whole)
{
    /* (the linkers differ in what they do then) */
    if (link.job.inputs.empty())
        return refuse(result.diagnostics, Status::Failed, "linker",
                      {"no input files"});
    if (link.job.options.output.empty())
        return refuse(result.diagnostics, Status::Failed, "linker",
                      {"the output has no name"});
    Storage storage;
    List<std::string_view> names;
    inputs_name(link, objects, storage, names);
    if (const std::string_view missing = missing_of(link.job); !missing.empty())
        return unimplemented(result.diagnostics, missing);
    request_make(link.job, names, threads, storage, link.request);

    port::Directory place;
    if (const std::string_view directory = link.job.place.directory;
        !directory.empty()) {
        place = port::Directory(storage.text_copy(directory).data());
        if (!place)
            return refuse(result.diagnostics, Status::SystemFailed, "linker",
                          {"cannot open the directory '", directory,
                           "': ", strerror(errno)});
        link.directory = place.dir();
    }
    if (link.job.options.garbage_listed && !link.listing.open())
        return refuse(result.diagnostics, Status::SystemFailed, "linker",
                      {"cannot make a scratch file: ", strerror(errno)});
    Recorder recorder(result.dependencies);
    link.host.context = &recorder;
    link.host.seen = Recorder::seen;
    link.host.time = link.job.time;
    link.host.messages = &link.messages.sink();
    bool units_left_whole = true;
    link.host.units_compiler = {.compile = link_units_compile,
                                .context = &units_left_whole};

    const JobEnd end =
        job_guarded(linker_enter, &link, "the link", link.last_words);
    if (!units_left_whole)
        shared_is_whole = false;
    recorder.sort();
    link.messages.give(result.diagnostics);
    link.last_words.give(result.diagnostics);
    const bool is_read =
        !link.job.options.garbage_listed || link.listing.finish(result.listing);
    if (end.how != Ended::ByReturn) {
        /* (a linker's state is guarded by its lock) */
        if (end.held_lock || end.how == Ended::ByBug)
            shared_is_whole = false;
        return end.how == Ended::ByBug ? Status::InternalError
                                       : Status::SystemFailed;
    }
    if (link.status)
        return lacks_input(link, result.dependencies) ? Status::SystemFailed
                                                      : Status::Failed;
    if (!is_read)
        return refuse(result.diagnostics, Status::SystemFailed, "linker",
                      {"cannot read a scratch file: ", strerror(errno)});
    return Status::Ok;
}

LinkResult link_run(const LinkJob &job,
                    common::VspanRange<const LinkObject> objects,
                    uint32_t threads, bool &shared_is_whole)
{
    LinkResult result;
    Link link(job);
    result.status = stages_run(link, objects, threads, result, shared_is_whole);
    return result;
}

} // namespace vroom
