/*
 * link.cpp: a link job run by its format's linker (link.h).
 *
 *   inputs_name -> link_words_make -> ld::link_with -> messages, dependencies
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
#include "link-words.h"
#include "port/path.h"
#include "port/sync.h"
#include "scratch-file.h"

namespace vroom
{

template <class T> using List = common::Owned<common::vector<T>>;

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
    bool read(List<uint8_t> &to)
    {
        close();
        return file.read(to);
    }

    ScratchFile file;
    FILE *stream = nullptr;
};

struct Link {
    const LinkJob &job;
    LinkWords words;
    port::Dir directory = port::CURRENT_DIR;
    ScratchStream messages, listing;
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

/* ---- the run ---- */

static void linker_enter(void *context)
{
    auto *link = static_cast<Link *>(context);
    List<char *> words; /* (the linkers write no word, and say so nowhere) */
    for (const char *word : link->words.words)
        words.push_back(const_cast<char *>(word));
    link->status =
        ld::link_with(link->words.format, static_cast<int>(words.size() - 1),
                      words.data(), link->directory, link->messages.stream,
                      link->listing.stream, link->host);
}

static Status refuse(LinkResult &result, Status status,
                     std::initializer_list<std::string_view> message)
{
    Storage text;
    result.diagnostics.add({.severity = Severity::Error,
                            .id = "linker",
                            .message = text.text_join(message)});
    return status;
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
                         LinkResult &result, bool &shared_is_whole)
{
    /* (the linkers differ in what they do then) */
    if (link.job.inputs.empty())
        return refuse(result, Status::Failed, {"no input files"});
    if (link.job.options.output.empty())
        return refuse(result, Status::Failed, {"the output has no name"});
    Storage storage;
    List<std::string_view> names;
    inputs_name(link, objects, storage, names);
    if (const Status status = link_words_make(link.job, names, storage,
                                              link.words, result.diagnostics);
        status != Status::Ok)
        return status;

    port::Directory place;
    if (const std::string_view directory = link.job.place.directory;
        !directory.empty()) {
        place = port::Directory(storage.text_copy(directory).data());
        if (!place)
            return refuse(result, Status::SystemFailed,
                          {"cannot open the directory '", directory,
                           "': ", strerror(errno)});
        link.directory = place.dir();
    }
    if (!link.messages.open() || !link.listing.open())
        return refuse(result, Status::SystemFailed,
                      {"cannot make a scratch file: ", strerror(errno)});
    Recorder recorder(result.dependencies);
    link.host.context = &recorder;
    link.host.seen = Recorder::seen;
    link.host.time = link.job.time;

    const JobEnd end = job_guarded(
        linker_enter, &link,
        {.messages = link.messages.file.descriptor(), .name = "the link"});
    recorder.sort();
    List<uint8_t> text;
    const bool is_read =
        link.messages.read(text) && link.listing.read(result.listing);
    const void *messages = text.data();
    linker_text_collect({static_cast<const char *>(messages), text.size()},
                        result.diagnostics);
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
        return refuse(result, Status::SystemFailed,
                      {"cannot read a scratch file: ", strerror(errno)});
    return Status::Ok;
}

LinkResult link_run(const LinkJob &job,
                    common::VspanRange<const LinkObject> objects,
                    bool &shared_is_whole)
{
    LinkResult result;
    Link link(job);
    result.status = stages_run(link, objects, result, shared_is_whole);
    return result;
}

} // namespace vroom
