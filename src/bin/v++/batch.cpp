/* batch.cpp: many commands in one process (batch.h) */
#include "batch.h"

#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>

#include "common/vector.h"
#include "frontend/cplusplus/c/cc.h"
#include "frontend/pp/pp.h"
#include "port/clock.h"
#include "port/fd.h"
#include "port/file.h"
#include "port/task.h"
#include "program.h"

namespace vxx
{

template <class T> using List = common::Owned<common::vector<T>>;

namespace
{
struct Batch {
    vroom::Storage storage;
    command::CommandLine line; /* what the commands have in common */
    bool compares = false;
    Streams streams;
    vroom::Session session{vroom::SessionOptions{.replays_headers = true}};
    List<std::string_view> jobs; /* the lines of the file */
    List<int> statuses;
};
} // namespace

/* the part of `text` before `separator`, which is taken off it */
static std::string_view part_take(std::string_view &text, char separator)
{
    std::string_view part = text;
    const size_t end = text.find(separator);
    if (end == std::string_view::npos) {
        text = {};
        return part;
    }
    part.remove_suffix(text.size() - end);
    text.remove_prefix(end + 1);
    return part;
}

/* a command, on whichever thread of the pool takes it */
static void job_run(void *context, size_t index)
{
    auto &batch = *static_cast<Batch *>(context);
    std::string_view rest = batch.jobs[static_cast<uint32_t>(index)];
    const std::string_view tokens = part_take(rest, '\x1f');
    List<std::string_view> words;
    words.push_back("vcc");
    if (batch.compares) {
        words.push_back("--cmp");
        words.push_back(tokens);
    } else {
        words.push_back("-o");
        words.push_back(port::NULL_DEVICE);
    }
    while (!rest.empty())
        words.push_back(part_take(rest, '\x1f'));
    command::CommandLine line = batch.line;
    line.words = words;
    batch.statuses[static_cast<uint32_t>(index)] =
        program_run(line, {.streams = batch.streams, .shared = &batch.session});
}

static void statistics_show()
{
    std::array<char, 2048> text{};
    pp::header_cache_statistics_format(text.data(), text.size());
    printf("%s\n", text.data());
    cc::declaration_cache_statistics_format(text.data(), text.size());
    printf("%s\n", text.data());
    cc::lazy_body_statistics(text.data(), text.size());
    printf("%s\n", text.data());
    cc::replay_coverage_statistics(text.data(), text.size());
    if (text[0])
        printf("%s\n", text.data());
    cc::replay_statistics(text.data(), text.size());
    if (text[0])
        printf("%s\n", text.data());
}

int batch_run(const command::CommandLine &line)
{
    Batch batch;
    batch.line = line;
    int threads = 6;
    bool shows_messages = false;
    for (size_t i = 3; i < line.words.size(); i++) {
        const std::string_view word = line.words[i];
        const bool has_value = i + 1 < line.words.size();
        if (word == "--cmp") {
            batch.compares = true;
        } else if (word == "--batch-err") {
            shows_messages = true;
        } else if (word == "-C" && has_value) {
            batch.line.directory = line.words[++i];
        } else if (word == "-j" && has_value) {
            threads = atoi(line.words[++i].data());
        } else {
            fprintf(stderr, "v++: --batch does not know '%.*s'\n",
                    static_cast<int>(word.size()), word.data());
            return 2;
        }
    }
    threads = std::clamp(threads, 1, 64);

    port::MappedFile file;
    port::FileStat information{};
    const std::string_view path = batch.storage.text_copy(line.words[2]);
    if (!port::file_map(path.data(), &file, &information)) {
        perror(path.data());
        return 2;
    }
    const void *bytes = file.p;
    std::string_view text(static_cast<const char *>(bytes), file.n);
    while (!text.empty())
        batch.jobs.push_back(part_take(text, '\n'));
    batch.statuses.resize(batch.jobs.size());

    const int nowhere = port::file_open_write(port::NULL_DEVICE);
    batch.streams = {.output = batch.compares && shows_messages ? 1 : nowhere,
                     .error = shows_messages ? 2 : nowhere};
    port::task_budget_set(threads);
    const double start = port::clock_seconds();
    /* (the pool's threads have a stack as large as main's) */
    port::task_parallel_for(batch.jobs.size(), threads, job_run, &batch, 0);
    const double seconds = port::clock_seconds() - start;

    uint32_t failed = 0;
    for (uint32_t i = 0; i < batch.jobs.size(); i++) {
        if (!batch.statuses[i])
            continue;
        constexpr uint32_t shown = 10;
        std::string_view job = batch.jobs[i];
        job.remove_prefix(job.rfind('\x1f') + 1);
        if (failed++ < shown)
            fprintf(stderr, "failed: %.*s\n", static_cast<int>(job.size()),
                    job.data());
    }
    statistics_show();
    printf("%u/%u ok; wall %.0f ms on %d threads\n", batch.jobs.size() - failed,
           batch.jobs.size(), seconds * 1e3, threads);
    return failed ? 1 : 0;
}

} // namespace vxx
