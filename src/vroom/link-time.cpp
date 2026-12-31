/*
 * link-time.cpp: -flto (doc/PLAN-lto.md).  A unit's object has the job that made it, and the link runs that job again
 * with the unit in place of the source: every choice is what it was.
 *
 *   units opened -> TakesDecision -> each unit compiled -> messages, in the units' order
 */
#include "vroom/link-time.h"

#include <algorithm>
#include <atomic>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>

#include "codegen/link-unit.h"
#include "common/hash-table.h"
#include "compile-options.h"
#include "compile.h"
#include "ld/ld.h"
#include "link-time.h"
#include "port/task.h"
#include "vroom/kept.h"
#include "vroom/serialize.h"

namespace vroom
{

bool link_time_possible(const Target &target)
{
    return target.system != System::Darwin &&
           target.system != System::Windows &&
           (target.architecture == Architecture::X64 ||
            target.architecture == Architecture::A64);
}

void link_job_write(const CompileJob &job, common::Buffer &bytes)
{
    static constexpr MacroAction kernel = {.text = "__KERNEL__"};
    CompileJob kept = {
        .source = {.path = job.source.path, .language = job.source.language},
        .target = job.target,
        .codegen = job.codegen,
        .diagnostics = job.diagnostics};
    /* (nothing else in the object depends on where it was compiled) */
    if (job.codegen.settings.debug.level != DebugInfo::None)
        kept.place.directory = job.place.directory;
    if (auto *cxx = std::get_if<CxxOptions>(&kept.source.language))
        cxx->modules = {};
    kept.preprocessor.predefined_macros = false;
    if (is_kernel(job)) /* the code generator asks */
        kept.preprocessor.actions = {&kernel, &kernel + 1};
    kept.codegen.settings.at_link_time = false;
    kept.diagnostics.expected = {};
    kept.inspection.vir = job.inspection.vir;
    job_write(kept, bytes);
}

namespace
{

struct UnitJobs {
    ld::LinkUnit *units;
    codegen::LinkUnit *opened; /* theirs */
    Kept<Diagnostics> *said;   /* of each */
    /* the names that an object of the link defines for good */
    const common::unordered_set<common::StringKey> *in_image;
    std::atomic<bool> failed;
    std::atomic<bool> shared_is_whole;
};

void unit_refuse(UnitJobs *jobs, uint32_t i, const char *wrong)
{
    refuse((*jobs->said)[i], Status::Failed, "link-time-unit",
           {jobs->units[i].path, ": ", wrong});
    jobs->failed = true;
}

void unit_open(void *arg, size_t at)
{
    const auto i = static_cast<uint32_t>(at);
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

void unit_compile(void *arg, size_t at)
{
    const auto i = static_cast<uint32_t>(at);
    auto *jobs = static_cast<UnitJobs *>(arg);
    ld::LinkUnit &input = jobs->units[i];
    codegen::LinkUnit &unit = jobs->opened[i];
    if (const char *wrong = unit.expand()) {
        unit_refuse(jobs, i, wrong);
        return;
    }
    Storage storage;
    CompileJob job;
    if (!job_read(unit.job(), storage, job)) {
        unit_refuse(jobs, i, "the unit's options are damaged");
        return;
    }
    bool shared_is_whole = true;
    unit.in_image = jobs->in_image;
    CompileResult result = compile_run(job, {.unit = &unit}, shared_is_whole);
    unit.shrink();
    if (!shared_is_whole)
        jobs->shared_is_whole = false;
    for (const Diagnostic &diagnostic : result.diagnostics.all())
        (*jobs->said)[i].add(diagnostic);
    if (result.status != Status::Ok || result.output.empty()) {
        unit_refuse(jobs, i, "cannot compile the unit");
        return;
    }
    input.object_size = result.output.size();
    input.object =
        static_cast<uint8_t *>(common::allocated(malloc(input.object_size)));
    memcpy(input.object, result.output.data(), input.object_size);
}

common::MessageLevel level_of(Severity severity)
{
    switch (severity) {
    case Severity::Note:
        return common::MessageLevel::Note;
    case Severity::Remark:
        return common::MessageLevel::Remark;
    case Severity::Warning:
        return common::MessageLevel::Warning;
    case Severity::Error:
        return common::MessageLevel::Error;
    case Severity::Fatal:
        break;
    }
    return common::MessageLevel::Fatal;
}

void diagnostic_give(const Diagnostic &diagnostic,
                     const common::MessageSink &messages)
{
    messages.take(messages.context, {.level = level_of(diagnostic.severity),
                                     .id = diagnostic.id,
                                     .text = diagnostic.message,
                                     .path = diagnostic.location.path,
                                     .line = diagnostic.location.line,
                                     .column = diagnostic.location.column,
                                     .source_line = diagnostic.source_line});
    for (const Diagnostic &note : diagnostic.notes)
        diagnostic_give(note, messages);
}

} // namespace

bool link_units_compile(void *context, ld::LinkUnit *units, uint32_t count,
                        const common::MessageSink &messages)
{
    List<codegen::LinkUnit> opened;
    opened.resize(count);
    Kept<Diagnostics> said;
    for (uint32_t i = 0; i < count; i++)
        said.add();
    common::Owned<common::unordered_set<common::StringKey>> in_image;
    for (uint32_t i = 0; i < count; i++)
        for (uint32_t k = 0; k < units[i].symbol_count; k++)
            if (units[i].symbols[k].is_in_image)
                in_image.insert(key_of(units[i].symbols[k].name));
    UnitJobs jobs = {.units = units,
                     .opened = opened.data(),
                     .said = &said,
                     .in_image = &in_image,
                     .failed = false,
                     .shared_is_whole = true};
    port::task_parallel_for(count, 0, unit_open, &jobs, 0);
    if (!jobs.failed) {
        TakesDecision(&jobs, count).run();
        port::task_parallel_for(count, 0, unit_compile, &jobs, 0);
    }
    for (uint32_t i = 0; i < count; i++) {
        opened[i].close();
        for (const Diagnostic &diagnostic : said[i].all())
            diagnostic_give(diagnostic, messages);
    }
    if (context && !jobs.shared_is_whole)
        *static_cast<bool *>(context) = false;
    return !jobs.failed;
}

} // namespace vroom
