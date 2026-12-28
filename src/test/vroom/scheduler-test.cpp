/*
 * scheduler-test.cpp: a small build on the library's public interface alone.
 *
 * Purpose: a user of vroom/ and command/ as vbuild will be one, to see that
 * the interface is enough: it keeps many prepared commands at once, finds from
 * their plans which link waits for which compile, runs the compiles on an
 * Executor, keeps objects in memory, and uses them again when nothing changed.
 * Boundary: a test, not the start of vbuild: no graph file, no dirtiness of
 * files, and the order of the jobs is the order of the commands.
 * The build's directory is made up, so a build ends where a link opens it.  The
 * sources are given, or missing where a compile is to fail.
 *
 *   vroom-scheduler-test              the tests; exit status 0: all hold
 *   vroom-scheduler-test --measure N  what N kept commands cost
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include <utility>

#include "command/command.h"
#include "common/hash-table.h"
#include "port/clock.h"
#include "vroom/executor.h"
#include "vroom/kept.h"
#include "vroom/serialize.h"
#include "vroom/session.h"
#include "vroom/staged-link.h"

namespace
{

int failures = 0;

void check(bool holds, const char *what)
{
    if (holds)
        return;
    fprintf(stderr, "scheduler-test: failed: %s\n", what);
    failures++;
}

template <class T> using List = common::Owned<common::vector<T>>;
using Bytes = common::VspanRange<const uint8_t>;

common::StringKey key_of(std::string_view text)
{
    return common::string_key(text.data(), static_cast<uint32_t>(text.size()));
}

/* ---- the scheduler ---- */

/* The objects of earlier compiles, by the key of the job.  (A real one looks at
   Dependencies as well: a key says nothing of what the files hold) */
class Store
{
  public:
    void put(uint64_t key, Bytes object)
    {
        objects.insert_or_assign(key, storage.array_copy<uint8_t>(object));
    }
    const Bytes *find(uint64_t key) const
    {
        const auto found = objects.find(key);
        return found == objects.end() ? nullptr : &found->second;
    }

  private:
    vroom::Storage storage;
    common::Owned<common::unordered_map<uint64_t, Bytes>> objects;
};

struct Counts {
    uint32_t compiled = 0; /* jobs that ran, whatever came of them */
    uint32_t reused = 0;
    uint32_t failed = 0;    /* of the compiles */
    uint32_t cancelled = 0; /* the same */
    uint32_t linked = 0;    /* links that had all their objects */
    uint32_t given_up = 0;  /* links that had not */
};

class Scheduler
{
  public:
    /* a command of the build; false: it cannot be prepared.  `line` may go */
    bool command_add(const command::CommandLine &line)
    {
        command::ParsedCommand parsed =
            command::parse(command::Dialect::Clang, line);
        if (!parsed.invocation())
            return false;
        vroom::Result<vroom::PreparedCommand> prepared =
            session.prepare(std::move(*parsed.invocation()));
        if (prepared.status != vroom::Status::Ok)
            return false;
        jobs_find(commands.add(std::move(prepared.value)));
        return true;
    }

    /* `text` in place of each source on disk */
    void sources_give(std::string_view text)
    {
        for (Unit &unit : units) {
            const vroom::GivenFile file = {.path = unit.job->source.path,
                                           .content = names.text_copy(text)};
            unit.job->place.given_files =
                names.array_copy<vroom::GivenFile>({&file, &file + 1});
            unit.key = vroom::compile_job_key(*unit.job, "test");
        }
    }

    /* `most`: the jobs that are submitted at once.  They are few, so that what
       comes next is still this one's to choose */
    Counts run(Store &store, uint32_t most, const vroom::StopFlag *stop)
    {
        Counts counts;
        List<bool> failed; /* by link: an object of it will not come */
        const uint32_t link_count = links.size();
        for (uint32_t i = 0; i < link_count; i++)
            failed.push_back(false);
        links_connect();

        vroom::Kept<vroom::CompileResult> results; /* links read their bytes */
        vroom::Executor executor({});
        vroom::Diagnostics diagnostics;
        uint32_t next = 0, running = 0;
        while (next < units.size() || running) {
            if (next < units.size() && running < most) {
                const uint32_t unit = next++;
                if (const Bytes *object = store.find(units[unit].key)) {
                    counts.reused++;
                    object_give(unit, *object, diagnostics);
                } else if (executor.submit(unit, *units[unit].job, stop,
                                           diagnostics) == vroom::Status::Ok) {
                    running++;
                }
                continue;
            }
            std::optional<vroom::Completion> done = executor.wait_one();
            if (!done)
                break;
            running--;
            counts.compiled++;
            const auto unit = static_cast<uint32_t>(done->id);
            const vroom::CompileResult &result =
                results.add(std::move(done->result));
            if (result.status == vroom::Status::Ok) {
                if (!result.time_used)
                    store.put(units[unit].key, result.output);
                object_give(unit, result.output, diagnostics);
                continue;
            }
            if (result.status == vroom::Status::Cancelled)
                counts.cancelled++;
            else
                counts.failed++;
            for (uint32_t use = units[unit].first_use; use != none;
                 use = uses[use].next)
                failed[uses[use].link] = true;
        }
        for (uint32_t i = 0; i < link_count; i++) {
            if (failed[i]) {
                counts.given_up++;
                continue;
            }
            last_link_status = links[i].finish(stop).status;
            counts.linked++;
        }
        return counts;
    }

    uint32_t unit_count() const
    {
        return units.size();
    }
    const vroom::CompileJob &job(uint32_t unit) const
    {
        return *units[unit].job;
    }
    uint64_t key(uint32_t unit) const
    {
        return units[unit].key;
    }
    vroom::Status last_link() const
    {
        return last_link_status;
    }

  private:
    static constexpr uint32_t none = UINT32_MAX;

    struct Unit {
        vroom::CompileJob *job;
        uint64_t key;
        uint32_t first_use = none;
    };
    /* a link that a unit's object goes to, and where */
    struct Use {
        uint32_t link, input;
        uint32_t next; /* of the same unit */
    };
    /* an input that is a file: maybe another command's object */
    struct Wanted {
        std::string_view path; /* whole */
        uint32_t link, input;
    };

    /* what a relative path of a job is, for every command */
    std::string_view whole_path(const vroom::JobPlace &place,
                                std::string_view path)
    {
        return path.starts_with('/')
                   ? path
                   : names.text_join({place.directory, "/", path});
    }

    void use_add(uint32_t unit, uint32_t link, uint32_t input)
    {
        uses.push_back(
            {.link = link, .input = input, .next = units[unit].first_use});
        units[unit].first_use = uses.size() - 1;
    }

    void jobs_find(vroom::PreparedCommand &command)
    {
        const uint32_t first = units.size();
        for (vroom::CompileJob &job : command.plan.compiles) {
            std::string_view &output = job.source.outputs.main;
            if (!output.empty())
                makers.insert_or_assign(key_of(whole_path(job.place, output)),
                                        units.size());
            output = {}; /* in memory: the links here are who read it */
            units.push_back(
                {.job = &job, .key = vroom::compile_job_key(job, "test")});
        }
        if (!command.plan.link)
            return;
        const vroom::LinkJob &link = *command.plan.link;
        const uint32_t number = links.size();
        links.add(vroom::StagedLink(session, link));
        for (uint32_t i = 0; i < link.inputs.size(); i++) {
            const vroom::PlannedLinkInput &input = link.inputs[i];
            if (const auto *own = std::get_if<vroom::CompiledInput>(&input))
                use_add(first + own->compile, number, i);
            else if (const auto *file = std::get_if<vroom::LinkInput>(&input);
                     file->kind == vroom::LinkInputKind::File)
                wanted.push_back({.path = whole_path(link.place, file->text),
                                  .link = number,
                                  .input = i});
        }
    }

    /* with all commands known: which file is whose object */
    void links_connect()
    {
        for (const Wanted &file : wanted) {
            const auto maker = makers.find(key_of(file.path));
            if (maker != makers.end())
                use_add(maker->second, file.link, file.input);
        }
        wanted.clear();
    }

    void object_give(uint32_t unit, Bytes object,
                     vroom::Diagnostics &diagnostics)
    {
        for (uint32_t use = units[unit].first_use; use != none;
             use = uses[use].next)
            if (links[uses[use].link].object_add(
                    uses[use].input,
                    {.name = units[unit].job->source.path, .contents = object},
                    diagnostics) != vroom::Status::Ok)
                check(false, "a link takes each of its objects");
    }

    vroom::Session session{{}};
    vroom::Storage names;
    vroom::Kept<vroom::PreparedCommand> commands; /* the jobs point into them */
    List<Unit> units;
    List<Use> uses;
    List<Wanted> wanted;
    common::Owned<common::unordered_map<common::StringKey, uint32_t>> makers;
    vroom::Kept<vroom::StagedLink> links;
    vroom::Status last_link_status = vroom::Status::Ok;
};

/* ---- the tests ---- */

/* `text`'s words as a command of /work; its memory is overwritten after it */
bool add(Scheduler &scheduler, std::string_view text)
{
    List<char> copy;
    for (const char c : text)
        copy.push_back(c);
    List<std::string_view> words;
    uint32_t begin = 0;
    for (uint32_t i = 0; i <= copy.size(); i++) {
        if (i < copy.size() && copy[i] != ' ')
            continue;
        words.push_back({copy.begin() + begin, i - begin});
        begin = i + 1;
    }
    const bool added =
        scheduler.command_add({.words = words,
                               .environment = {},
                               .directory = "/work",
                               .default_target = "x86_64-linux-gnu",
                               .resource_directory = "/vroom"});
    memset(copy.begin(), 'X', copy.size());
    return added;
}

/* two objects, a program of them and one more source, and one of one of them.
   (-nostdlib: the machine that runs the test may have no C library to link) */
bool build_add(Scheduler &scheduler, bool define)
{
    const bool kept = add(scheduler, "clang -c a.c -o o/a.o") &&
              add(scheduler, define
                                 ? "clang -DN -c b.c -o o/b.o"
                                 : "clang -c b.c -o o/b.o") &&
              add(scheduler, "clang -nostdlib c.c o/a.o /work/o/b.o "
                             "-o program") &&
              add(scheduler, "clang -nostdlib o/a.o -o other") &&
              scheduler.unit_count() == 3;
    check(kept, "four commands are kept");
    return kept;
}

void objects_put(const Scheduler &scheduler, Store &store)
{
    const uint8_t object[] = {1, 2, 3};
    for (uint32_t i = 0; i < scheduler.unit_count(); i++)
        store.put(scheduler.key(i), {object, object + 3});
}

void keeps_what_it_was_told()
{
    Scheduler scheduler;
    if (!build_add(scheduler, true))
        return;
    const vroom::CompileJob &job = scheduler.job(1);
    check(job.source.path == "b.c" && job.place.directory == "/work" &&
              job.preprocessor.actions.size() == 1 &&
              job.preprocessor.actions[0].text == "N",
          "a kept job does not need its command line");
    check(!add(scheduler, "clang --version") && !add(scheduler, "clang -c"),
          "what is no compile or link is not kept");
}

void compiles_all()
{
    Scheduler scheduler;
    if (!build_add(scheduler, false))
        return;
    Store store;
    const Counts counts = scheduler.run(store, 2, nullptr);
    /* (there are no such sources) */
    check(counts.compiled == 3 && counts.failed == 3 && !counts.reused,
          "each compile that fails comes back once");
    check(counts.given_up == 2 && !counts.linked,
          "a link without its objects is given up");

    Scheduler given;
    if (!build_add(given, false))
        return;
    given.sources_give("int shared(int x) { return x + 1; }\n");
    const Counts made = given.run(store, 2, nullptr);
    check(made.compiled == 3 && !made.failed && made.linked == 2 &&
              given.last_link() == vroom::Status::SystemFailed,
          "with its sources, both links get their objects");
    Scheduler later;
    if (!build_add(later, false))
        return;
    later.sources_give("int shared(int x) { return x + 1; }\n");
    const Counts again = later.run(store, 2, nullptr);
    check(!again.compiled && again.reused == 3,
          "and the objects are used again");
}

void uses_objects_again()
{
    Store store;
    Scheduler first;
    if (!build_add(first, false))
        return;
    objects_put(first, store);
    const Counts all = first.run(store, 2, nullptr);
    check(all.reused == 3 && !all.compiled && all.linked == 2 &&
              first.last_link() == vroom::Status::SystemFailed,
          "with every object at hand, both links reach the linker");

    Scheduler second;
    if (!build_add(second, true))
        return;
    const Counts changed = second.run(store, 2, nullptr);
    /* (whose source is not there) */
    check(changed.reused == 2 && changed.compiled == 1 &&
              changed.given_up == 1 && changed.linked == 1,
          "another -D compiles that unit, and only its link waits for it");
}

void stops()
{
    Scheduler scheduler;
    if (!build_add(scheduler, false))
        return;
    Store store;
    vroom::StopFlag stop;
    stop.request();
    const Counts counts = scheduler.run(store, 8, &stop);
    check(counts.cancelled == 3 && !counts.failed && counts.given_up == 2,
          "a build that is stopped still gets every job back");
}

/* an executor that goes while jobs are queued */
void leaves_jobs()
{
    Scheduler scheduler;
    if (!build_add(scheduler, false))
        return;
    vroom::Executor executor({});
    vroom::Diagnostics diagnostics;
    for (uint32_t i = 0; i < 100; i++)
        check(executor.submit(i, scheduler.job(i % 3), nullptr, diagnostics) ==
                  vroom::Status::Ok,
              "a job is queued");
    check(executor.wait_one().has_value(), "one of them ends");
}

/* a command as a large project's are: `number` is its source's */
void large_command(Scheduler &scheduler, uint32_t number)
{
    char text[4096];
    int size = snprintf(text, sizeof(text),
                        "clang++ -MMD -MF o/unit%u.o.d "
                        "-std=c++20 -O2 -g -fno-exceptions -fno-rtti "
                        "-fvisibility=hidden -fPIC -Wall -Wextra "
                        "-Wno-unused-parameter -ffunction-sections "
                        "-fdata-sections -march=x86-64-v3",
                        number);
    for (int i = 0; i < 20; i++)
        size += snprintf(text + size, sizeof(text) - static_cast<size_t>(size),
                         " -DPROJECT_FEATURE_%d=1 -I../../third_party/part%d/"
                         "include",
                         i, i);
    snprintf(text + size, sizeof(text) - static_cast<size_t>(size),
             " -c ../../source/unit%u.cc -o o/unit%u.o", number, number);
    if (!add(scheduler, text))
        check(false, "a large command is kept");
}

void keeps_many()
{
    Scheduler scheduler;
    for (uint32_t i = 0; i < 2000; i++)
        large_command(scheduler, i);
    Store store;
    const Counts counts = scheduler.run(store, 32, nullptr);
    check(scheduler.unit_count() == 2000 && counts.compiled == 2000 &&
              counts.failed == 2000,
          "two thousand kept commands each come back once");
}

/* what the process has in memory, in bytes; 0: this system does not say so */
size_t memory_used()
{
    FILE *file = fopen("/proc/self/statm", "r");
    unsigned long total = 0, resident = 0;
    if (!file)
        return 0;
    if (fscanf(file, "%lu %lu", &total, &resident) != 2)
        resident = 0;
    fclose(file);
    return size_t{resident} * 4096;
}

void measure(uint32_t count)
{
    Scheduler scheduler;
    large_command(scheduler, 0);
    const size_t memory = memory_used();
    const double start = port::clock_seconds();
    for (uint32_t i = 1; i <= count; i++)
        large_command(scheduler, i);
    const double kept = port::clock_seconds();
    const size_t used = memory_used() - memory;
    Store store;
    scheduler.run(store, 32, nullptr);
    const double end = port::clock_seconds();
    printf("%u commands: %.1f us and %zu bytes each to keep, %.1f us each to "
           "run\n",
           count, (kept - start) * 1e6 / count, used / count,
           (end - kept) * 1e6 / count);
    printf("  of which a PreparedCommand is %zu bytes (Invocation %zu, Plan "
           "%zu) and a CompileJob %zu\n",
           sizeof(vroom::PreparedCommand), sizeof(vroom::Invocation),
           sizeof(vroom::Plan), sizeof(vroom::CompileJob));
}

} // namespace

int main(int argc, char **argv)
{
    if (argc == 3 && std::string_view(argv[1]) == "--measure") {
        const long count = strtol(argv[2], nullptr, 10);
        if (count <= 0 || count > 1000000)
            return 2;
        measure(static_cast<uint32_t>(count));
        return failures != 0;
    }
    keeps_what_it_was_told();
    compiles_all();
    uses_objects_again();
    stops();
    leaves_jobs();
    keeps_many();
    return failures != 0;
}
