/*
 * virprove: is each pass's output a refinement of its input (SPEC-vir.md 10.1), for every input, by Alive2 and
 * Z3?  Reads what `v++ -fvir-dump-after=all` prints, as virtest --equiv-dump does, which runs the same pairs on
 * a few inputs.  doc/PLAN-vir-alive2.md says what a verdict means and what is not covered.
 *
 *   virprove [-j N] [--unroll N] [--timeout MS] [--limit S] [--pass NAME] [--print] [-v]
 *            [--at-most VERDICT=N]... DUMP...
 *
 * A pair is checked in a process of its own, with a time limit: Z3 may take any time and any memory.
 * Exit status 1: a pair was refuted, or more got a verdict than --at-most says.
 */
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "smt/smt.h"
#include "tools/transform.h"
#include "translate.h"
#include "util/config.h"

namespace virprove
{
namespace
{

/* what is known about a pair, the strongest first */
enum class Verdict : uint8_t {
    Proved,  /* for every input */
    Bounded, /* for every input whose loops run at most --unroll times */
    Assumed, /* proved, if no pointer is read where part of one was overwritten */
    Vacuous, /* the source is undefined for every input: nothing was checked */
    Refuted, /* there is a counterexample */
    Unknown, /* out of time, or the counterexample may be the translation's */
    Unsupported,
    Broken, /* the checker failed */
};
constexpr std::array verdict_names = {"proved",      "bounded", "assumed",
                                      "vacuous",     "refuted", "unknown",
                                      "unsupported", "broken"};
constexpr size_t verdict_count = std::size(verdict_names);

struct Options {
    unsigned jobs = 1;
    unsigned unroll = 4;
    unsigned query_ms = 10000;
    unsigned limit_s = 60; /* of a pair */
    std::string pass;      /* only this one */
    bool expect = false;   /* each dump's `; expect` line, not "none refuted" */
    /* more pairs of a verdict than this are an error */
    std::array<unsigned, verdict_count> most = []() {
        std::array<unsigned, verdict_count> any = {};
        any.fill(UINT_MAX);
        return any;
    }();
    bool print = false;   /* the pairs as Alive2 sees them */
    bool verbose = false; /* a line per pair, not just the refuted ones */
};

struct Pair {
    std::string_view function, pass;
    std::string_view before, after; /* `; slots` and the unit */
    std::string_view expected;      /* verdict, or `verdict: reason` */
};

struct Outcome {
    Verdict verdict = Verdict::Broken;
    std::string message;
};

/* ---- one pair ---- */

struct LoadedUnit {
    std::vector<uint32_t> slot_ids; /* the functions' names for its slots */
    vir::Unit unit = {.version = 0};
    vir::Function function = {};

    explicit LoadedUnit(std::string_view text)
    {
        constexpr std::string_view slots = "; slots";
        if (text.starts_with(slots)) {
            const std::string line(text.substr(0, text.find('\n')));
            std::istringstream ids(line.substr(slots.size()));
            uint32_t id = 0;
            while (ids >> id)
                slot_ids.push_back(id);
            text.remove_prefix(std::min(line.size() + 1, text.size()));
        }
        vir::ParseError error = {};
        vir::unit_init(&unit);
        if (!vir::parse(&unit, text.data(), text.size(), &error))
            throw std::runtime_error("the unit does not parse");
        if (unit.functions.size() != 1)
            throw Unsupported("not one function in the unit");
    }
    ~LoadedUnit()
    {
        vir::unit_free(&unit);
    }
    LoadedUnit(const LoadedUnit &) = delete;
    LoadedUnit &operator=(const LoadedUnit &) = delete;
    /* into the thread's context: the function loaded before is gone (vir.h) */
    const vir::Function &load()
    {
        vir::function_load(&function, &unit, 0);
        return function;
    }
};

bool has_loop(const IR::BasicBlock &block,
              std::map<const IR::BasicBlock *, bool> *open)
{
    const auto [at, added] = open->try_emplace(&block, true);
    if (!added)
        return at->second;
    for (const IR::BasicBlock &next : block.targets()) {
        if (has_loop(next, open))
            return true;
    }
    (*open)[&block] = false;
    return false;
}

/* in the message of a vacuous pair */
constexpr const char *HAS_LOOPS = "in the rounds unrolled\n";

/* loops unrolled that many times */
Outcome check_unrolled(const Pair &pair, const Options &options,
                       unsigned unroll, Reach reach)
{
    LoadedUnit before(pair.before), after(pair.after);
    Interface interface;
    interface.add(before.load(), before.unit, before.slot_ids, true);
    interface.add(after.load(), after.unit, after.slot_ids, false);
    interface.reach = reach;
    if (reach != Reach::Everything && !interface.is_held())
        return {.verdict = Verdict::Unknown, .message = ""};

    util::config::disable_undef_input = true;
    util::config::disable_poison_input = true;
    /* (unrolled below) */
    util::config::src_unroll_cnt = 0;
    util::config::tgt_unroll_cnt = 0;
    smt::set_query_timeout(std::to_string(options.query_ms));
    smt::smt_initializer solver;

    tools::Transform transform;
    transform.src =
        translate(before.load(), before.unit, before.slot_ids, interface);
    transform.tgt =
        translate(after.load(), after.unit, after.slot_ids, interface);
    std::map<const IR::BasicBlock *, bool> source_open, target_open;
    const bool loops = has_loop(transform.src.getBB("b0"), &source_open) ||
                       has_loop(transform.tgt.getBB("b0"), &target_open);
    if (options.print)
        transform.print(std::cout);
    /* Alive2 runs the blocks in their order, and leaves out one that comes before all of its predecessors. */
    for (IR::Function *function : {&transform.src, &transform.tgt}) {
        function->unroll(unroll);
        function->topSort();
    }
    transform.preprocess();
    tools::TransformVerify verifier(transform, false);
    if (!verifier.getTypings())
        return {.verdict = Verdict::Broken,
                .message = "the translation does not type-check"};
    const util::Errors errors = verifier.verify();
    std::ostringstream text;
    errors.printWarnings(text);
    if (errors) {
        text << errors;
        if (!errors.isUnsound())
            return {.verdict = Verdict::Unknown, .message = text.str()};
        for (const GlobalSymbol &global : interface.globals) {
            if (global.is_literal)
                return {.verdict = Verdict::Unknown,
                        .message =
                            "reads a string literal the unit does not hold\n" +
                            text.str()};
        }
        if (interface.has_shared_slots())
            return {.verdict = Verdict::Unknown,
                    .message = "a counterexample, where an exposed slot is "
                               "anyone's memory\n" +
                               text.str()};
        if (interface.stores_object_address && interface.pointers_are_words)
            return {.verdict = Verdict::Unknown,
                    .message = "a counterexample, where an object's address in "
                               "memory is a number\n" +
                               text.str()};
        if (interface.source_round_trips > interface.target_round_trips &&
            !interface.round_trips_fold())
            return {.verdict = Verdict::Unknown,
                    .message = "a counterexample, where an address made a "
                               "number and a pointer again is anyone's\n" +
                               text.str()};
        return {.verdict = Verdict::Refuted, .message = text.str()};
    }
    if (errors.hasWarnings()) {
        if (loops)
            text << HAS_LOOPS;
        return {.verdict = Verdict::Vacuous, .message = text.str()};
    }
    std::vector<std::string_view> rests = interface.assumptions();
    if (!rests.empty()) {
        if (loops)
            rests.push_back("loops are bounded");
        std::string message;
        for (std::string_view reason : rests) {
            if (!message.empty())
                message += "; ";
            message += reason;
        }
        return {.verdict = Verdict::Assumed, .message = message};
    }
    if (loops)
        return {.verdict = Verdict::Bounded, .message = ""};
    return {.verdict = Verdict::Proved, .message = ""};
}

/* A loop that runs longer than it was unrolled never returns, and nothing was checked: unrolled further then. */
Outcome check(const Pair &pair, const Options &options, Reach reach)
{
    unsigned unroll = options.unroll;
    try {
        while (true) {
            Outcome outcome = check_unrolled(pair, options, unroll, reach);
            const bool never_returns =
                outcome.verdict == Verdict::Unknown &&
                outcome.message.find("doesn't reach a return") !=
                    std::string::npos;
            /* (undefined for every input, or for those that leave the loop so soon) */
            const bool may_return_later =
                outcome.verdict == Verdict::Vacuous &&
                outcome.message.find(HAS_LOOPS) != std::string::npos &&
                unroll < 16;
            if ((!never_returns || unroll >= 64) && !may_return_later)
                return outcome;
            unroll *= 2;
        }
    } catch (const Unsupported &why) {
        return {.verdict = Verdict::Unsupported, .message = why.reason};
    } catch (const util::AliveException &why) {
        return {.verdict = Verdict::Unknown, .message = why.msg};
    } catch (const std::bad_alloc &) {
        return {.verdict = Verdict::Unknown, .message = "out of memory"};
    } catch (const std::exception &why) {
        return {.verdict = Verdict::Broken, .message = why.what()};
    }
}

/* the child: its verdict's digit and the message to fd */
[[noreturn]] void check_in_child(const Pair &pair, const Options &options,
                                 Reach reach, int fd)
{
    const rlimit memory = {.rlim_cur = uint64_t{4} << 30,
                           .rlim_max = uint64_t{4} << 30};
    setrlimit(RLIMIT_DATA, &memory);
    alarm(options.limit_s);
    const Outcome outcome = check(pair, options, reach);
    std::cout.flush();
    const std::string line =
        static_cast<char>('0' + static_cast<int>(outcome.verdict)) +
        outcome.message;
    if (write(fd, line.data(), line.size()) < 0)
        _exit(2);
    _exit(0);
}

/* ---- the run ---- */

struct Child {
    pid_t process;
    int fd;
    size_t pair;
    Reach reach;
    Outcome first; /* with Reach::Everything, where this is the second check */
    std::string output;
    std::chrono::steady_clock::time_point start;
};

struct Summary {
    std::map<std::string, std::array<unsigned, verdict_count>, std::less<>>
        passes;
    std::array<unsigned, verdict_count> total = {};
    unsigned unexpected = 0;
    std::map<std::string, unsigned> reasons; /* of what is not decided */
};

std::string first_line(const std::string &text)
{
    const size_t start = text.find_first_not_of("*\n");
    if (start == std::string::npos)
        return "";
    return text.substr(start, text.find('\n', start) - start);
}

/* what the child said, or how it ended */
Outcome outcome_of(const Child &child, int status)
{
    if (WIFSIGNALED(status) && WTERMSIG(status) == SIGALRM)
        return {.verdict = Verdict::Unknown, .message = "time limit"};
    if (child.output.empty())
        return {.verdict = Verdict::Broken,
                .message = "the checker ended without a verdict"};
    return {.verdict = static_cast<Verdict>(child.output[0] - '0'),
            .message = child.output.substr(1)};
}

/* What to check the pair with again, after this outcome of the whole claim: a time limit may be due to pointers that
   reach everything, and a counterexample to an access over the end of one object of outside memory into the next.
   (That a number reaches another object is a true counterexample, 6.7.) */
Reach second_reach(const Outcome &outcome)
{
    if (outcome.verdict == Verdict::Unknown)
        return Reach::NumbersHeld;
    if (outcome.verdict == Verdict::Refuted)
        return Reach::PointersHeld;
    return Reach::Everything;
}

void record(const Child &child, const Outcome &outcome,
            const std::vector<Pair> &pairs, const Options &options,
            Summary *summary)
{
    const Pair &pair = pairs[child.pair];
    const auto kind = static_cast<size_t>(outcome.verdict);
    auto &row = summary->passes[std::string(pair.pass)];
    row[kind]++;
    summary->total[kind]++;
    const std::string reason = first_line(outcome.message);
    std::string said = verdict_names[kind];
    if (!reason.empty())
        said += ": " + reason;
    if (outcome.verdict > Verdict::Refuted ||
        outcome.verdict == Verdict::Assumed)
        summary->reasons[said]++;
    if (options.expect) {
        /* (what a counterexample or an error says is no part of it) */
        if (outcome.verdict == Verdict::Refuted)
            said = verdict_names[kind];
        if (said != pair.expected) {
            summary->unexpected++;
            printf("%.*s: %.*s: expected \"%.*s\", got \"%s\"\n",
                   static_cast<int>(pair.pass.size()), pair.pass.data(),
                   static_cast<int>(pair.function.size()), pair.function.data(),
                   static_cast<int>(pair.expected.size()), pair.expected.data(),
                   said.c_str());
        }
        return;
    }
    if (options.verbose || outcome.verdict == Verdict::Refuted ||
        outcome.verdict == Verdict::Broken) {
        const std::chrono::duration<double> time =
            std::chrono::steady_clock::now() - child.start;
        printf("%-11s %5.1fs %.*s: %.*s", verdict_names[kind], time.count(),
               static_cast<int>(pair.pass.size()), pair.pass.data(),
               static_cast<int>(pair.function.size()), pair.function.data());
        if (outcome.verdict == Verdict::Refuted)
            printf("\n%s", outcome.message.c_str());
        else if (!reason.empty())
            printf(": %s", reason.c_str());
        printf("\n");
        fflush(stdout);
    }
}

Child child_start(const std::vector<Pair> &pairs, size_t pair,
                  const Options &options, Reach reach, Outcome &&first)
{
    std::array<int, 2> ends = {};
    if (pipe(ends.data())) {
        perror("virprove: pipe");
        exit(2);
    }
    fflush(stdout);
    const pid_t process = fork();
    if (process < 0) {
        perror("virprove: fork");
        exit(2);
    }
    if (!process) {
        close(ends[0]);
        check_in_child(pairs[pair], options, reach, ends[1]);
    }
    close(ends[1]);
    return {.process = process,
            .fd = ends[0],
            .pair = pair,
            .reach = reach,
            .first = std::move(first),
            .output = "",
            .start = std::chrono::steady_clock::now()};
}

Summary check_all(const std::vector<Pair> &pairs, const Options &options)
{
    Summary summary;
    std::vector<Child> children;
    size_t next = 0;
    while (next < pairs.size() || !children.empty()) {
        while (next < pairs.size() && children.size() < options.jobs)
            children.push_back(
                child_start(pairs, next++, options, Reach::Everything, {}));
        std::vector<pollfd> waits;
        for (const Child &child : children)
            waits.push_back({.fd = child.fd, .events = POLLIN, .revents = 0});
        if (poll(waits.data(), waits.size(), -1) < 0)
            continue;
        for (size_t k = children.size(); k-- > 0;) {
            if (!waits[k].revents)
                continue;
            std::array<char, 4096> data = {};
            const ssize_t got = read(children[k].fd, data.data(), data.size());
            if (got > 0) {
                children[k].output.append(data.data(),
                                          static_cast<size_t>(got));
                continue;
            }
            int status = 0;
            close(children[k].fd);
            waitpid(children[k].process, &status, 0);
            Outcome outcome = outcome_of(children[k], status);
            if (children[k].reach == Reach::Everything) {
                const Reach reach = second_reach(outcome);
                if (reach != Reach::Everything) {
                    const auto start = children[k].start;
                    children[k] = child_start(pairs, children[k].pair, options,
                                              reach, std::move(outcome));
                    children[k].start = start;
                    continue;
                }
            } else if (outcome.verdict != Verdict::Assumed &&
                       outcome.verdict != Verdict::Refuted) {
                outcome = children[k].first;
            }
            record(children[k], outcome, pairs, options, &summary);
            children.erase(children.begin() + static_cast<ptrdiff_t>(k));
        }
    }
    return summary;
}

/* ---- the dump: `; function NAME after PASS`, a `; slots` line, the unit ---- */

void pairs_read(std::string_view text, const Options &options,
                std::vector<Pair> *pairs, unsigned *functions)
{
    constexpr std::string_view expect = "; expect ";
    std::string_view expected;
    if (text.starts_with(expect))
        expected = text.substr(expect.size(), text.find('\n') - expect.size());
    constexpr std::string_view head = "; function ";
    std::map<std::string_view, std::string_view> last;
    std::set<std::pair<std::string_view, std::string_view>> seen;
    /* (a warning of the compile may stand before the first) */
    size_t at = 0;
    if (!text.starts_with(head))
        at = std::min(text.find("\n; function "), text.size() - 1) + 1;
    while (at < text.size()) {
        size_t next = text.find("\n; function ", at);
        if (next == std::string_view::npos)
            next = text.size();
        else
            next++;
        const std::string_view section = text.substr(at, next - at);
        at = next;
        const std::string_view line = section.substr(0, section.find('\n'));
        const size_t after = line.find(" after ");
        if (after == std::string_view::npos || line.size() == section.size()) {
            fprintf(stderr, "virprove: not a dump's section: %.*s\n",
                    static_cast<int>(line.size()), line.data());
            exit(2);
        }
        const std::string_view name =
            line.substr(head.size(), after - head.size());
        const std::string_view pass = line.substr(after + 7);
        std::string_view unit = section.substr(line.size() + 1);
        const auto [previous, is_new] = last.try_emplace(name, unit);
        if (is_new)
            ++*functions;
        /* (canon is the first row: what the front end built, not a pass's work) */
        if (!is_new && pass != "canon" && previous->second != unit &&
            (options.pass.empty() || options.pass == pass))
            pairs->push_back({.function = name,
                              .pass = pass,
                              .before = previous->second,
                              .after = unit,
                              .expected = expected});
        previous->second = unit;
    }
}

void row_print(const char *name, const std::array<unsigned, verdict_count> &row)
{
    unsigned total = 0;
    for (unsigned count : row)
        total += count;
    printf("%-28s %6u", name, total);
    for (unsigned count : row)
        printf(" %11u", count);
    printf("\n");
}

[[noreturn]] void usage()
{
    fprintf(stderr,
            "usage: virprove [-j N] [--unroll N] [--timeout MS] [--limit S] "
            "[--pass NAME] [--expect] [--at-most VERDICT=N]... [--print] "
            "[-v] DUMP...\n");
    exit(2);
}

unsigned number_read(const char *text)
{
    char *end = nullptr;
    const unsigned long value = strtoul(text, &end, 10);
    if (!*text || *end || value > 1000000)
        usage();
    return static_cast<unsigned>(value);
}

/* VERDICT=N */
void most_read(const char *text, Options *options)
{
    const std::string_view all = text;
    const size_t equals = all.find('=');
    for (size_t k = 0; k < verdict_count; k++) {
        if (all.substr(0, equals) == verdict_names[k] &&
            equals != std::string_view::npos) {
            options->most[k] = number_read(text + equals + 1);
            return;
        }
    }
    usage();
}

int run(int argc, char **argv)
{
    Options options;
    std::vector<std::string> texts;
    for (int i = 1; i < argc; i++) {
        const std::string_view argument = argv[i];
        const bool has_value = i + 1 < argc;
        if (argument == "-v") {
            options.verbose = true;
        } else if (argument == "--expect") {
            options.expect = true;
        } else if (argument == "--print") {
            options.print = true;
        } else if (argument == "-j" && has_value) {
            options.jobs = std::max(1u, number_read(argv[++i]));
        } else if (argument == "--unroll" && has_value) {
            options.unroll = std::max(1u, number_read(argv[++i]));
        } else if (argument == "--timeout" && has_value) {
            options.query_ms = number_read(argv[++i]);
        } else if (argument == "--limit" && has_value) {
            options.limit_s = number_read(argv[++i]);
        } else if (argument == "--at-most" && has_value) {
            most_read(argv[++i], &options);
        } else if (argument == "--pass" && has_value) {
            options.pass = argv[++i];
        } else if (argument.starts_with("-")) {
            usage();
        } else {
            std::ifstream file(argv[i], std::ios::binary);
            std::stringstream all;
            all << file.rdbuf();
            if (!file) {
                fprintf(stderr, "virprove: cannot read %s\n", argv[i]);
                return 2;
            }
            texts.push_back(std::move(all).str());
        }
    }
    if (texts.empty())
        usage();

    std::vector<Pair> pairs;
    unsigned functions = 0;
    for (const std::string &text : texts) {
        const unsigned known = functions;
        pairs_read(text, options, &pairs, &functions);
        if (functions == known) {
            fprintf(stderr, "virprove: a dump without a function\n");
            return 2;
        }
    }
    const Summary summary = check_all(pairs, options);

    printf("\n%-28s %6s", "pass", "pairs");
    for (const char *name : verdict_names)
        printf(" %11s", name);
    printf("\n");
    for (const auto &[name, row] : summary.passes)
        row_print(name.c_str(), row);
    row_print("total", summary.total);
    std::vector<std::pair<unsigned, std::string>> reasons;
    for (const auto &[reason, count] : summary.reasons)
        reasons.emplace_back(count, reason);
    std::sort(reasons.begin(), reasons.end(), std::greater<>());
    printf("\n");
    for (const auto &[count, reason] : reasons)
        printf("%6u %s\n", count, reason.c_str());
    printf("%u functions, %zu changes\n", functions, pairs.size());
    const auto count = [&](Verdict verdict) {
        return summary.total[static_cast<size_t>(verdict)];
    };
    if (count(Verdict::Broken))
        return 2;
    bool too_many = false;
    for (size_t k = 0; k < verdict_count; k++) {
        if (summary.total[k] <= options.most[k])
            continue;
        printf("%u %s, more than %u\n", summary.total[k], verdict_names[k],
               options.most[k]);
        too_many = true;
    }
    if (options.expect)
        return summary.unexpected || pairs.empty() || too_many;
    return count(Verdict::Refuted) || too_many;
}

} // namespace
} // namespace virprove

int main(int argc, char **argv)
{
    return virprove::run(argc, argv);
}
