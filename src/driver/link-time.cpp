/*
 * link-time.cpp: -flto (doc/PLAN-lto.md).  A unit's object has the words of the command line that made it, and the
 * link runs that job again with the unit in place of the source: every option means what it meant.
 */
#include <algorithm>
#include <string_view>

#include "driver-internal.h"
#include "codegen/emit.h"
#include "codegen/link-unit.h"
#include "common/hash.h"
#include "common/hash-table.h"
#include "driver/link-time.h"
#include "port/fd.h"
#include "port/task.h"

namespace driver
{
namespace
{

/* what only says where the job's files go: the same source gives the same object under any names of those */
bool names_output(std::string_view word, bool *takes_next)
{
    for (std::string_view option : {"-MF", "-MT", "-MQ", "-MJ", "-o"})
        if (word.starts_with(option)) {
            *takes_next = word == option;
            return true;
        }
    *takes_next = false;
    return word == "-MD" || word == "-MMD" || word == "-MP" || word == "-MG";
}

struct UnitJobs {
    ld::LinkUnit *units;
    codegen::LinkUnit *opened; /* theirs */
    int errfd;
    std::atomic<bool> failed;
};

void unit_refuse(UnitJobs *jobs, size_t i, const char *wrong)
{
    dprintf(jobs->errfd, "vcc: error: %s: %s\n", jobs->units[i].path, wrong);
    jobs->failed = true;
}

void unit_open(void *arg, size_t i)
{
    auto *jobs = static_cast<UnitJobs *>(arg);
    const ld::LinkUnit &input = jobs->units[i];
    if (const char *wrong = jobs->opened[i].open(
            static_cast<const char *>(static_cast<const void *>(input.bytes)),
            input.size))
        unit_refuse(jobs, i, wrong);
}

/* where the program's definition of a name is offered */
struct Offer {
    uint32_t unit, symbol;
};

/* how much less a function may cost that is only called from one that was taken, in percent (clang's
   -import-instr-evolution-factor) */
constexpr uint32_t COST_DECAY = 70;
constexpr uint32_t COST_FIRST = UINT32_MAX / 100;
constexpr uint32_t COST_SECOND = 63;

/* Which functions each unit takes from others, and what those must give for them.  By the tables of the units alone,
   on one thread, so that it depends on nothing but the inputs and their order. */
class TakesDecision
{
  public:
    explicit TakesDecision(UnitJobs *of, uint32_t n) : jobs(of), count(n)
    {
    }
    void run();

  private:
    struct Wanted {
        uint32_t unit, symbol, cost;
    };
    UnitJobs *jobs;
    uint32_t count;
    common::Owned<common::unordered_map<common::StringKey, Offer>> offers;
    common::Owned<common::vector<Wanted>> work;
    common::Owned<common::vector<uint32_t>> references;
    common::Owned<common::unordered_set<uint64_t>> taken;

    void offers_collect();
    void want(uint32_t unit, std::string_view name, uint32_t cost);
    void want(uint32_t unit, Offer offer, uint32_t cost);
    void unit_decide(uint32_t unit);
};

common::StringKey key_of(std::string_view name)
{
    return common::string_key(name.data(), static_cast<uint32_t>(name.size()));
}

void TakesDecision::offers_collect()
{
    common::Owned<common::unordered_set<common::StringKey>> kept;
    for (uint32_t i = 0; i < count; i++) {
        const ld::LinkUnit &unit = jobs->units[i];
        const codegen::LinkExports &exports = jobs->opened[i].exports();
        jobs->opened[i].given.resize(exports.symbol_count());
        kept.clear();
        for (uint32_t k = 0; k < unit.symbol_count; k++)
            if (unit.symbols[k].is_kept)
                kept.insert(key_of(unit.symbols[k].name));
        for (uint32_t k = 0; k < exports.symbol_count(); k++)
            if (exports.symbol(k).place == codegen::LinkPlace::Outside &&
                exports.has_function(k) &&
                kept.contains(key_of(exports.name(k))))
                offers.try_emplace(key_of(exports.name(k)),
                                   Offer{.unit = i, .symbol = k});
    }
}

void TakesDecision::want(uint32_t unit, Offer offer, uint32_t cost)
{
    const codegen::LinkUnit &from = jobs->opened[offer.unit];
    if (offer.unit == unit || !from.exports().has_function(offer.symbol) ||
        from.options() != jobs->opened[unit].options() ||
        from.exports().cost(offer.symbol) > cost ||
        !taken.insert(uint64_t{offer.unit} << 32 | offer.symbol).second)
        return;
    work.push_back({.unit = offer.unit, .symbol = offer.symbol, .cost = cost});
}

void TakesDecision::want(uint32_t unit, std::string_view name, uint32_t cost)
{
    if (const auto known = offers.find(key_of(name)); known != offers.end())
        want(unit, known->second, cost);
}

void TakesDecision::unit_decide(uint32_t unit)
{
    const ld::LinkUnit &input = jobs->units[unit];
    codegen::LinkUnit &opened = jobs->opened[unit];
    taken.clear();
    work.clear();
    for (uint32_t k = 0; k < input.symbol_count; k++)
        if (!input.symbols[k].is_defined)
            want(unit, input.symbols[k].name, COST_FIRST);
    /* breadth first: the nearest call says how much a function may cost */
    uint32_t at = 0;
    while (at < work.size()) { /* (which grows) */
        const Wanted wanted = work[at++];
        codegen::LinkUnit &from = jobs->opened[wanted.unit];
        const codegen::LinkExports &exports = from.exports();
        opened.takes.push_back({.from = &exports, .symbol = wanted.symbol});
        jobs->units[wanted.unit].is_taken_from = true;
        uint32_t cost = COST_SECOND;
        if (wanted.cost != COST_FIRST)
            cost = wanted.cost * COST_DECAY / 100;
        references.clear();
        exports.references(wanted.symbol, &references);
        for (uint32_t symbol : references) {
            from.given[symbol] = 1;
            if (exports.symbol(symbol).place == codegen::LinkPlace::Outside)
                want(unit, exports.name(symbol), cost);
            else
                want(unit, Offer{.unit = wanted.unit, .symbol = symbol}, cost);
        }
    }
    std::sort(opened.takes.begin(), opened.takes.end(),
              [](const codegen::LinkTake &a, const codegen::LinkTake &b) {
                  if (a.from != b.from)
                      return a.from <
                             b.from; /* (in one array: the inputs' order) */
                  return a.symbol < b.symbol;
              });
}

void TakesDecision::run()
{
    offers_collect();
    if (offers.empty())
        return;
    for (uint32_t i = 0; i < count; i++)
        unit_decide(i);
}

void unit_compile(void *arg, size_t i)
{
    auto *jobs = static_cast<UnitJobs *>(arg);
    ld::LinkUnit &input = jobs->units[i];
    codegen::LinkUnit &unit = jobs->opened[i];
    if (const char *wrong = unit.expand()) {
        unit_refuse(jobs, i, wrong);
        return;
    }
    /* the directory, then the arguments */
    common::vector<char *> words{};
    std::string_view left = unit.command();
    while (!left.empty()) {
        const size_t length = left.find('\0');
        words.push_back(const_cast<char *>(left.data()));
        left.remove_prefix(length + 1);
    }
    const int count = static_cast<int>(words.size()) - 1;
    words.push_back(nullptr);
    LinkTimeJob job = {.unit = &unit, .path = input.path};
    Environment environment = {.outfd = 1, .errfd = jobs->errfd};
    if (*words[0])
        environment.cwd = words[0];
    environment.link_time = &job;
    if (job_run(count, words.data() + 1, &environment) || !job.object) {
        dprintf(jobs->errfd, "vcc: error: %s: cannot compile the unit\n",
                input.path);
        jobs->failed = true;
    }
    input.object = job.object;
    input.object_size = job.object_size;
    words.release();
    unit.shrink();
}

} // namespace

VPRIV void link_command_make(const Job *job, const Environment *env,
                             common::Buffer *out)
{
    /* (nothing else in the object depends on where it was compiled) */
    if (job->debug && env->cwd)
        common::buffer_string_append(out, env->cwd);
    else if (job->debug) {
        std::array<char, 4096> here;
        common::buffer_string_append(
            out, port::path_current_directory(here.data(), here.size()));
    }
    common::buffer_append(out, "", 1);
    for (int i = 0; i < job->pp_options.argc; i++) {
        const char *word = job->pp_options.argv[i];
        bool takes_next = false;
        if (!i)
            word = "v++"; /* (as named by who ran it) */
        else if (names_output(word, &takes_next)) {
            i += takes_next;
            continue;
        }
        common::buffer_append(out, word, strlen(word) + 1);
    }
}

/* the words but the source's name, where headers are, macros, warnings and the language's edition: two units may differ
   in those, and one be C and the other C++, and still take each other's functions */
VPRIV uint64_t link_options_hash(const Job *job)
{
    uint64_t hash = common::fnv1a_seed;
    for (int i = 1; i < job->pp_options.argc; i++) {
        const std::string_view word = job->pp_options.argv[i];
        bool takes_next = false;
        if (names_output(word, &takes_next)) {
            i += takes_next;
            continue;
        }
        bool is_where = false;
        for (std::string_view option : {"-I", "-D", "-U", "-isystem", "-iquote",
                                        "-idirafter", "-include", "-imacros"})
            if (word.starts_with(option)) {
                is_where = true;
                i += word == option;
                break;
            }
        if (is_where || word.starts_with("-W") || word.starts_with("-std=") ||
            link_is_source(word.data()))
            continue;
        hash = common::hash_fnv1a(word.data(), word.size() + 1, hash);
    }
    /* (Rust's functions are not C++'s: alias tags, the personality) */
    return common::hash_combine(hash, job->rust != 0);
}

VPRIV void link_time_job_set(Job *job)
{
    job->stdin_src = "";
    job->stdin_len = 0;
    job->depfile = nullptr;
    job->dependency_file_mode = 0;
    job->dependency_print_mode = 0;
    job->pch_path = nullptr;
    job->pch_ignore = 1;
    job->include_text.n = 0;
    job->include_macros_text.n = 0;
}

VPRIV int job_compile_link_unit(const Job *job, pp::Context *p,
                                const Environment *env, const cc::Options *co)
{
    cc::Unit *unit = nullptr;
    int failed = 1;
    if (const char *wrong = env->link_time->unit->read(p, co, &unit))
        dprintf(job->errfd, "vcc: error: %s: %s\n", env->link_time->path,
                wrong);
    else
        failed = codegen::codegen_built_unit_emit(unit) != 0;
    codegen::codegen_built_unit_close(unit);
    return failed;
}

bool link_units_compile(ld::LinkUnit *units, uint32_t count, FILE *err)
{
    fflush(err);
    common::Owned<common::vector<codegen::LinkUnit>> opened;
    opened.resize(count);
    UnitJobs jobs = {.units = units,
                     .opened = opened.data(),
                     .errfd = fileno(err),
                     .failed = false};
    if (jobs.errfd < 0)
        jobs.errfd = 2;
    port::task_parallel_for(count, 0, unit_open, &jobs, 0);
    if (!jobs.failed) {
        TakesDecision(&jobs, count).run();
        port::task_parallel_for(count, 0, unit_compile, &jobs, 0);
    }
    for (codegen::LinkUnit &unit : opened)
        unit.close();
    return !jobs.failed;
}

} // namespace driver
