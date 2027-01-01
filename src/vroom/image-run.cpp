/*
 * image-run.cpp: a compile by an image of the library (image-run.h).
 *
 * The image is made by a compile whose only text is the library's header of all
 * headers.  It runs on a stack of its own, in the zone, and leaves it behind the
 * header; what is there then is the file.  In this process or in a later one the
 * compile is entered again, is given the unit's names and macros, and ends as
 * the unit's.
 */
#include "image-run.h"

#include <algorithm>
#include <array>
#include <bit>
#include <errno.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#ifndef _WIN32
#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "common/fail.h"
#include "common/owned-array.h"
#include "frontend/cplusplus/c/cc.h"
#include "frontend/cplusplus/owned.h"
#include "frontend/lex/lex.h"
#include "port/image-zone.h"
#include "port/job-regions.h"
#include "port/stack-guard.h"
#include "port/stack-switch.h"
#include "vroom/header-boundary.h"
#include "vroom/header-image.h"
#include "vroom/serialize.h"
#include "vroom/storage.h"
#include "vroom/unit-watch.h"

namespace vroom
{

#ifndef _WIN32

namespace
{

/* the images of a directory together: the oldest go when there are more */
constexpr uint64_t directory_limit = uint64_t{5} << 30;
/* the library's header that includes all others, by its directory */
constexpr std::string_view all_headers = "/__v/all.h";

/* what the file says of itself: this, the files that were read, the paths that
   had none, and their text */
struct About {
    uint64_t key;
    uint32_t read, absent;
    /* there is none for this key, and these say why: nothing is mapped */
    uint32_t is_refused;
    uint32_t unused;
};

/* a file as it was read; `changed` no call sets, so that one which keeps its
   own time is seen too */
struct ReadFile {
    uint64_t device, inode, size;
    int64_t modified, changed; /* nanoseconds */
    uint32_t path, unused;     /* in the text */
};

struct Root {
    port::StackPlace inside, outside;
    Storage storage;
    CompileJob job;
    CompileRun how;
    HeaderBoundary boundary;
    BoundaryStop *stop = nullptr;
    CompileResult result;
    bool is_whole = true;
    bool has_ended = false;
};
static_assert(sizeof(Root) <= port::zone_root_size);

Root &root()
{
    return *static_cast<Root *>(port::zone_root());
}

int64_t nanoseconds(const timespec &time)
{
    return int64_t{time.tv_sec} * 1'000'000'000 + time.tv_nsec;
}

bool file_state(const char *path, ReadFile &state)
{
    struct stat st = {};
    if (stat(path, &st) != 0)
        return false;
    state.device = st.st_dev;
    state.inode = st.st_ino;
    state.size = static_cast<uint64_t>(st.st_size);
    state.modified = nanoseconds(st.st_mtim);
    state.changed = nanoseconds(st.st_ctim);
    return true;
}

/* ---- the job of an image ---- */

/* the image's job, and the lines that make a unit of it the job's */
struct ImageJob {
    CompileJob job;
    std::string_view definitions;
};

/* a macro that the system's or the library's headers may ask for: it is the
   image's too */
bool is_for_headers(std::string_view name)
{
    return name.starts_with('_') || name == "NDEBUG";
}

/* null, or what there is no image for */
const char *image_job_make(const CompileJob &job, Storage &storage,
                           ImageJob &image)
{
    const auto *language = std::get_if<CxxOptions>(&job.source.language);
    if (!language || job.source.is_module_unit || job.source.is_header ||
        job.source.is_preprocessed || job.source.path == "-" ||
        !job.place.given_files.empty())
        return "this kind of source";
    if (job.action != CompileAction::Object)
        return "an output other than an object";
    if (job.target.system != System::Linux)
        return "the target's system";
    /* (the line table's files are in the order that they are read) */
    if (job.codegen.settings.debug.level != DebugInfo::None)
        return "debug information";
    if (!job.preprocessor.precompiled.path.empty())
        return "a precompiled header";
    std::string_view library;
    for (const IncludeDirectory &d : job.system_directories)
        if (d.path.ends_with("/cxx"))
            library = d.path;
    if (library.empty())
        return "another library";

    List<MacroAction> kept;
    List<std::string_view> names;
    common::OwnedBuffer lines;
    for (const MacroAction &action : job.preprocessor.actions) {
        if (action.kind == MacroActionKind::Include) {
            common::buffer_format_append(lines.get(), "#include \"%.*s\"\n",
                                         static_cast<int>(action.text.size()),
                                         action.text.data());
            continue;
        }
        if (action.kind != MacroActionKind::Define)
            return "a -U or -imacros";
        const std::string_view text = action.text;
        const size_t equal = text.find('=');
        const std::string_view name(text.data(), std::min(equal, text.size()));
        /* (what a later one says of an earlier is for the ordinary compile) */
        for (const std::string_view earlier : names)
            if (earlier == name)
                return "a macro defined twice";
        names.push_back(name);
        if (is_for_headers(name)) {
            kept.push_back(action);
            continue;
        }
        std::string_view value = "1";
        if (equal != std::string_view::npos)
            value = {text.data() + equal + 1, text.size() - equal - 1};
        if (value.find_first_of("\n\r\\") != std::string_view::npos)
            return "a macro's value";
        common::buffer_format_append(
            lines.get(), "#define %.*s %.*s\n", static_cast<int>(name.size()),
            name.data(), static_cast<int>(value.size()), value.data());
    }
    const std::string_view header = storage.text_join({library, all_headers});
    kept.push_back({.kind = MacroActionKind::Include, .text = header});
    image.job = job;
    image.job.time = 0;
    image.job.source.path = header;
    image.job.source.outputs = {};
    image.job.preprocessor.actions = storage.array_copy<MacroAction>(kept);
    image.definitions = storage.text_copy({lines.data(), lines->n});
    return nullptr;
}

/* ---- the file ---- */

/* whether the files are what the image was made of.  false: it is to be made
   again */
bool is_current(const port::ZoneFile &file, uint64_t key, About &about)
{
    if (file.about_size < sizeof about)
        return false;
    memcpy(&about, file.about, sizeof about);
    const auto *read = std::bit_cast<const ReadFile *>(
        static_cast<const unsigned char *>(file.about) + sizeof about);
    const auto *absent = std::bit_cast<const uint32_t *>(read + about.read);
    const auto *text = std::bit_cast<const char *>(absent + about.absent);
    if (about.key != key)
        return false;
    for (uint32_t i = 0; i < about.read; i++) {
        ReadFile now = {};
        if (!file_state(text + read[i].path, now) ||
            now.device != read[i].device || now.inode != read[i].inode ||
            now.size != read[i].size || now.modified != read[i].modified ||
            now.changed != read[i].changed)
            return false;
    }
    for (uint32_t i = 0; i < about.absent; i++)
        if (access(text + absent[i], F_OK) == 0)
            return false;
    return true;
}

/* false: a file was written since `began`, and which of its texts was read is
   not known */
bool about_make(const BoundaryStop &stop, uint64_t key, int64_t began,
                bool is_refused, List<char> &bytes)
{
    List<ReadFile> read;
    List<uint32_t> absent;
    List<char> text;
    for (const char *name : stop.read) {
        ReadFile state = {};
        if (!file_state(name, state) || state.modified >= began ||
            state.changed >= began)
            return false;
        state.path = text.size();
        text.append_range(std::string_view(name));
        text.push_back(0);
        read.push_back(state);
    }
    for (const char *name : stop.absent) {
        absent.push_back(text.size());
        text.append_range(std::string_view(name));
        text.push_back(0);
    }
    const About about = {.key = key,
                         .read = read.size(),
                         .absent = absent.size(),
                         .is_refused = is_refused,
                         .unused = 0};
    const auto add = [&bytes](const void *from, size_t size) {
        bytes.append_range(
            std::string_view(static_cast<const char *>(from), size));
    };
    add(&about, sizeof about);
    add(read.data(), read.size() * sizeof(ReadFile));
    add(absent.data(), absent.size() * sizeof(uint32_t));
    add(text.data(), text.size());
    return !read.empty();
}

struct CachedFile {
    std::string_view name;
    uint64_t size;
    int64_t used;
};

/* the files that were used last stay, as many as the limit allows */
void directory_trim(const char *directory)
{
    DIR *d = opendir(directory);
    if (!d)
        return;
    Storage storage;
    List<CachedFile> files;
    uint64_t all = 0;
    while (const dirent *entry = readdir(d)) {
        const std::string_view name(entry->d_name);
        struct stat st = {};
        if (!name.ends_with(".image") ||
            fstatat(dirfd(d), entry->d_name, &st, 0) != 0)
            continue;
        files.push_back({.name = storage.text_copy(name),
                         .size = static_cast<uint64_t>(st.st_size),
                         .used = nanoseconds(st.st_mtim)});
        all += static_cast<uint64_t>(st.st_size);
    }
    std::sort(files.begin(), files.end(),
              [](const CachedFile &a, const CachedFile &b) {
                  return a.used < b.used;
              });
    for (const CachedFile &f : files) {
        if (all <= directory_limit)
            break;
        if (unlinkat(dirfd(d), f.name.data(), 0) == 0)
            all -= f.size;
    }
    closedir(d);
}

/* ---- the run ---- */

/* HeaderBoundary::reached, on the zone's stack */
void at_boundary(void * /*context*/, HeaderBoundary & /*boundary*/,
                 BoundaryStop &stop)
{
    Root &r = root();
    r.stop = &stop;
    if (stop.has_ended)
        return;
    cc::tables_ready(); /* (what each unit would do again) */
    port::stack_switch(r.inside, r.outside);
}

void compile_inside(void * /*context*/)
{
    Root &r = root();
    r.result = compile_run(r.job, r.how, r.is_whole);
    r.has_ended = true;
    port::stack_switch(r.inside, r.outside);
}

/* what the front end is told of a unit that is not the one without an image.
   Only data of this process may be used: the watch is the image's */
const HeaderImage *running;

/* ---- what had no image ---- */

/* DIR/missed: a hash table of the compiles for which an image was no use, one
   word each, the later in place of the earlier.  Nothing but the time that a
   compile takes goes by it */
constexpr uint64_t missed_slots = 1 << 16;
/* this process's compile in it; 0: nothing is kept */
uint64_t compile_key;

uint64_t missed_word(uint64_t compile)
{
    timespec now = {};
    clock_gettime(CLOCK_REALTIME_COARSE, &now);
    const auto day = static_cast<uint64_t>(now.tv_sec / (24 * 60 * 60));
    return (compile & ~uint64_t{0xfff}) | (day & 0xfff);
}

int missed_open(const HeaderImage &image, int flags)
{
    Storage storage;
    const int file =
        open(storage.text_join({image.directory, "/missed"}).data(),
             flags | O_CLOEXEC | O_NOFOLLOW, 0600);
    struct stat st = {};
    if (file >= 0 && (fstat(file, &st) != 0 || !S_ISREG(st.st_mode) ||
                      st.st_uid != geteuid())) {
        close(file);
        return -1;
    }
    return file;
}

off_t missed_place()
{
    return static_cast<off_t>((compile_key >> 12) % missed_slots *
                              sizeof(uint64_t));
}

bool missed_before(const HeaderImage &image)
{
    const int file = missed_open(image, O_RDONLY);
    if (file < 0)
        return false;
    uint64_t word = 0;
    const bool is_there = pread(file, &word, sizeof word, missed_place()) ==
                              static_cast<ssize_t>(sizeof word) &&
                          word == missed_word(compile_key);
    close(file);
    return is_there;
}

void unit_missed(const char *why, const char *what)
{
    Storage storage;
    running->again(running->context, storage.text_join({why, " ", what}));
}

uintptr_t stack_limit()
{
    return std::bit_cast<uintptr_t>(port::zone_stack()) + port::page_size() +
           VSTACK_GUARD_RESERVE;
}

/* the image's compile as far as the end of the header.  false: there is none
   to be had, and the process has to begin again */
bool image_make(const CompileJob &job)
{
    Root &r = *new (common::OwnedPlacement{}, port::zone_root()) Root;
    common::Buffer bytes = {};
    job_write(job, bytes);
    if (!job_read({bytes.p, bytes.n}, r.storage, r.job))
        return false;
    r.boundary.reached = at_boundary;
    r.boundary.watch = unit_watch(unit_missed);
    r.how = {.boundary = &r.boundary};
    port::stack_guard_limit = stack_limit();
    r.inside = port::stack_begin(port::zone_stack(), port::zone_stack_size,
                                 compile_inside, nullptr);
    port::stack_switch(r.outside, r.inside);
    return !r.has_ended && r.stop && !r.boundary.missed &&
           r.stop->diagnostics.all().empty();
}

/* goes on behind the header as the job's unit */
void image_enter(const CompileJob &job, const ImageJob &image,
                 CompileResult &result)
{
    Root &r = root();
    r.boundary.names = {.source = job.source.path,
                        .output = job.source.outputs.main,
                        .depfile = job.source.outputs.depfile,
                        .depfile_targets = job.source.outputs.depfile_targets};
    if (!image.definitions.empty())
        r.stop->definitions = image.definitions.data();
    /* (nothing that the image has is given back: a page would be copied) */
    cplusplus::process_ends_after_job = true;
    port::process_shares_job = true;
    /* (the exit that the image has is another process's) */
    jmp_buf exit;
    if (setjmp(exit)) {
        running->again(running->context, "gave up");
        return;
    }
    common::job_jb = &exit;
    r.boundary.exit = &exit;
    const uintptr_t outer_limit = port::stack_guard_limit;
    port::stack_guard_limit = stack_limit();
    port::stack_switch(r.outside, r.inside);
    port::stack_guard_limit = outer_limit;
    common::job_jb = nullptr;
    if (r.boundary.missed)
        running->again(running->context, "missed");
    if (r.result.status != Status::Ok)
        running->again(running->context, "failed");
    if (r.result.time_used)
        running->again(running->context, "time");
    result = std::move(r.result);
}

} // namespace

bool image_compile(const CompileJob &job, const CompileRun &how,
                   CompileResult &result)
{
    Storage storage;
    ImageJob image;
    struct stat program = {};
    if (!how.is_last || how.boundary || how.unit || !port::zone_possible() ||
        stat("/proc/self/exe", &program) != 0)
        return false;
    if (const char *why = image_job_make(job, storage, image)) {
        if (how.image->is_told)
            (void)fprintf(stderr, "image: none for %s\n", why);
        return false;
    }
    running = how.image;
    common::OwnedBuffer build;
    common::buffer_format_append(
        build.get(), "%llx %llx %llx %llx %llx",
        static_cast<unsigned long long>(program.st_dev),
        static_cast<unsigned long long>(program.st_ino),
        static_cast<unsigned long long>(program.st_size),
        static_cast<unsigned long long>(nanoseconds(program.st_mtim)),
        static_cast<unsigned long long>(nanoseconds(program.st_ctim)));
    /* (not prefix_key: the image goes on with the options that it was made
       with, also those that change only the output) */
    const uint64_t key = compile_job_key(image.job, {build.data(), build->n});
    common::OwnedBuffer path;
    common::buffer_format_append(path.get(), "%.*s/%016llx",
                                 static_cast<int>(how.image->directory.size()),
                                 how.image->directory.data(),
                                 static_cast<unsigned long long>(key));
    const std::string_view lock_path =
        storage.text_copy({path.data(), path->n});
    common::buffer_string_append(path.get(), ".image");

    ReadFile source = {};
    if (file_state(storage.text_copy(job.source.path).data(), source)) {
        for (const uint64_t part :
             {key, source.device, source.inode, source.size,
              static_cast<uint64_t>(source.changed),
              static_cast<uint64_t>(common::hash_string(
                  image.definitions.data(),
                  static_cast<uint32_t>(image.definitions.size())))})
            compile_key = common::hash_combine(compile_key, part);
    }
    if (how.image->is_missed)
        return false;
    if (missed_before(*how.image)) {
        if (how.image->is_told)
            (void)fprintf(stderr, "image: not used: missed before\n");
        return false;
    }

    /* (a thread of its own would not be in the image) */
    lex::file_prefetch_set(false);

    port::ZoneFile file;
    About about = {};
    if (port::zone_file_open(path.data(), file)) {
        if (is_current(file, key, about)) {
            if (about.is_refused) {
                port::zone_file_close(file);
                return false;
            }
            (void)futimens(file.descriptor, nullptr);
            if (!port::zone_load(file)) {
                port::zone_file_close(file);
                return false;
            }
            image_enter(job, image, result);
            return true;
        }
        port::zone_file_close(file);
    }

    /* one process makes it; the others do not wait */
    const std::string_view directory = storage.text_copy(how.image->directory);
    (void)mkdir(directory.data(), 0777);
    const int lock = open(lock_path.data(), O_RDWR | O_CREAT | O_CLOEXEC, 0666);
    if (lock < 0)
        return false;
    if (flock(lock, LOCK_EX | LOCK_NB) != 0 || !port::zone_map()) {
        close(lock);
        return false;
    }
    timespec now = {};
    clock_gettime(CLOCK_REALTIME_COARSE, &now);
    port::zone_open();
    const bool is_made = image_make(image.job);
    port::zone_close();
    const char *wrong = "the library does not compile without a message";
    List<char> bytes;
    if (root().stop &&
        about_make(*root().stop, key, nanoseconds(now), false, bytes)) {
        root().outside = {}; /* (this process's) */
        if (is_made)
            wrong = port::zone_write(path.data(), bytes.data(), bytes.size(),
                                     root().inside.stack);
        /* (the next compile would try the same) */
        bytes.clear();
        if (wrong &&
            about_make(*root().stop, key, nanoseconds(now), true, bytes))
            (void)port::zone_refuse(path.data(), bytes.data(), bytes.size());
    } else {
        wrong = "a file of the library is being written";
    }
    if (wrong && how.image->is_told)
        (void)fprintf(stderr, "image: not made: %s\n", wrong);
    directory_trim(directory.data());
    (void)unlink(lock_path.data());
    close(lock);
    if (!is_made)
        running->again(running->context, "not made");
    image_enter(job, image, result);
    return true;
}

void image_missed_keep(const HeaderImage &image)
{
    if (!image.is_missed || !compile_key)
        return;
    const uint64_t word = missed_word(compile_key);
    const int file = missed_open(image, O_WRONLY | O_CREAT);
    if (file < 0)
        return;
    /* (not kept: it is tried again) */
    (void)!pwrite(file, &word, sizeof word, missed_place());
    close(file);
}

#else

void image_missed_keep(const HeaderImage & /*image*/)
{
}

bool image_compile(const CompileJob & /*job*/, const CompileRun & /*how*/,
                   CompileResult & /*result*/)
{
    return false;
}

#endif

} // namespace vroom
