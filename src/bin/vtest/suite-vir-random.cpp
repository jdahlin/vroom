/*
 * The vir-random suite: random functions (vir-functions.cpp) run in VIR's interpreter before and after each pass that
 * changes them, for every pass there is: each alone, all of them in the order -O2 runs them, and in random orders.
 * vir-slots does the same for the passes on stack slots, with functions that have little else.
 * A failure names the unit or the pass, which rerun it.  --full runs more units; VTEST_SEED=N begins at unit N.
 * A pass that changes none of the functions fails too, as does a unit most of which was not compared.
 */
#include "check.h"
#include "collector.h"
#include "random.h"
#include "vir/pass.h"
#include "vir-functions.h"
#include "virtest-text.h"
#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>

namespace vtest_suite
{

namespace
{

constexpr int FUNCTIONS = 200;      /* of a unit */
constexpr int COMPARED_LEAST = 190; /* the rest: too many steps */
constexpr int UNITS_MOST =
    40; /* looked through for functions that a pass changes */

/* -O2's order as codegen/vir/pass-table.cpp has it (a copy: only that no pass is missing is checked) */
constexpr const char *O2_ORDER =
    "canon,tail-recursion,slot-copies,promote,trivial,math-calls,slot-f"
    "orwarding,dead-stores,fold-constants,address-sink,unused-allocatio"
    "ns,delete-loops,unroll,unroll-branches,simplify,loop-entry-fold,si"
    "mplify,tested-values,unroll-branches,simplify,join-blocks,slot-cop"
    "ies,aggregate-copy,vector-constants,vector-elements,slot-address-l"
    "oads,slot-forwarding,dead-stores,overwritten-stores,slot-copies,me"
    "rge-slot-stores,slot-copies,lane-moves,pair-loads,slot-halves,prom"
    "ote,float-parameters,trivial,const-calls,simplify,tail-recursion,merge-"
    "slot-st"
    "ores,promote,simplify,dead-branc"
    "hes,fill-loops,delete-loops,vector-constants,dead-stores,null-chec"
    "ks,narrow-parameters,simplify,switch-values,condition-merge,thread"
    "-branches,unread-stores,slot-halves,promote,simplify,if-conversion"
    ",unroll,simplify,unroll,simplify,constant-division,sorted-table,"
    "vectorize,vecto"
    "rize-rest,search-loops,hoist-loop-constants,dead-params,join-blocks,lane-"
    "moves,"
    "simplify,dead-stores,vector-scalars,float-extremes,loop-pairs,floa"
    "t-pairs,merge-stores,pair-stores,overwritten-stores,factor-sums,si"
    "mplify,lane-moves,lane-division,address-clone,row-offsets,address-"
    "offsets,carry-placement,separate-loops,guard-loops,hoist-loop-load"
    "s,group-invariants,hoist-loop-values,sink-loop-stores,promote,trivial,"
    "wide-stores,p"
    "ointer-inductions,loop-bases,induction-offsets,dead-params,widen-counters,"
    "common-values,hoist-loop-"
    "constants,unroll-two,unroll-counted,address-offsets,hoist-loop-add"
    "resses,hoist-loop-loads,rotate-loops,hoist-loop-loads,hoist-loop-v"
    "alues,falling-indexes,loop-carried-loads,joined-loads,count-down,address-"
    "sink,step-"
    "compare,incr"
    "ement-sink,float-extremes,pair-compares,branch-sink,load-sink,byte-swap,"
    "rota"
    "te-form,wide-products,compact,redundant-extensions,demanded-bytes,"
    "dead-values,cold-blocks";

/* passes of the registry that these functions do not test */
struct Unreached {
    std::string_view pass;
    const char *why = "";
};
constexpr std::array<Unreached, 10> unreached = {{
    {.pass = "compact",
     .why = "a function that is read, or that a pass returns, is compact "
            "already; the passes that make nops call its code"},
    {.pass = "separate-loops",
     .why = "no generated loop goes back to its header from two blocks; vir"},
    {.pass = "const-calls", .why = "no function calls floor or its like; vir"},
    {.pass = "byte-swap", .why = "no function reverses a value's bytes; vir"},
    {.pass = "slot-halves", .why = "vir-slots"},
    {.pass = "slot-address-loads", .why = "vir-slots"},
    {.pass = "fill-loops", .why = "no unit declares memset; vcc's fill-loops"},
    {.pass = "sorted-table",
     .why = "no unit has a constant table; vcc's sorted_table_search"},
    {.pass = "search-loops",
     .why = "no function looks for an element of an array; vir-shape's "
            "search-loops"},
    {.pass = "unused-allocations", .why = "no function allocates memory"},
}};

bool is_unreached(std::string_view pass)
{
    return std::ranges::find(unreached, pass, &Unreached::pass) !=
           unreached.end();
}

/* name is one of the comma-separated list's */
bool is_in_list(std::string_view list, std::string_view name)
{
    while (!list.empty()) {
        const size_t end = std::min(list.find(','), list.size());
        if (list.substr(0, end) == name)
            return true;
        list.remove_prefix(std::min(end + 1, list.size()));
    }
    return false;
}

/* the first unit's number: VTEST_SEED, so that a nightly run has functions of its own */
long long first_unit()
{
    if (const char *e = getenv("VTEST_SEED"))
        return atoll(e);
    return 0;
}

/* the number behind the first `label` of text */
int number_behind(const char *text, const char *label)
{
    const char *at = strstr(text, label);
    if (!at)
        return 0;
    return atoi(at + strlen(label));
}

/* unit's functions run before and after each pass of the list: the failure, or null; adds how many of those whose
   runs were compared `counted` changed.  Every second unit is arm64's: a dozen passes ask for the target. */
char *unit_check(long long unit, const char *list, const char *counted,
                 int *changed)
{
    char *text = nullptr, *printed = nullptr;
    size_t size = 0;
    const char *target = "x86_64-linux";
    if (unit % 2)
        target = "arm64-linux";
    FILE *out = open_memstream(&text, &size);

    functions_begin(out, target);
    for (int k = 0; k < FUNCTIONS; k++)
        function_write(out, k,
                       static_cast<unsigned long long>(unit) * 1000003ULL +
                           static_cast<unsigned long long>(k) * 7919ULL);
    fclose(out);
    char *failure = nullptr;
    if (virtest_text({"--equiv", "--each", "--own-calls", "--passes", list,
                      "--seeds", "3", "unit.vir"},
                     text, size, &printed) != 0)
        failure =
            text_format("%.1500s\n%s", printed, function_text(text, printed));
    const int equal = number_behind(printed, " functions: ");
    if (!failure && equal < COMPARED_LEAST)
        failure = text_format("only %d of %d functions were compared\n%.500s",
                              equal, FUNCTIONS, printed);
    char *line = text_format("equiv: %s: ", counted);
    for (const char *at = printed; (at = strstr(at, line)); at++)
        *changed += atoi(at + strlen(line));
    free(line);
    free(printed);
    free(text);
    return failure;
}

/* every pass twice, in an order made of the unit's number (malloc'ed) */
char *shuffled_passes(long long unit)
{
    Random random = {.state = static_cast<unsigned long long>(unit)};
    uint32_t count = 0;
    const vir::PassInfo *passes = vir::pass_list(&count);
    common::vector<const char *> names;
    for (uint32_t k = 0; k < 2 * count; k++)
        names.push_back(passes[k % count].name);
    for (auto k = size_t{names.size()}; k > 1; k--)
        std::swap(names[k - 1], names[random.below(k)]);
    char *list = nullptr;
    size_t size = 0;
    FILE *out = open_memstream(&list, &size);
    fputs("canon", out);
    for (const char *name : names)
        fprintf(out, ",%s", name);
    fclose(out);
    return list;
}

char *judge_order(void *, const Instance &instance)
{
    const long long unit = atoll(instance.value("unit"));
    int changed = 0;

    if (!strcmp(instance.value("order"), "O2")) {
        uint32_t count = 0;
        const vir::PassInfo *passes = vir::pass_list(&count);
        for (uint32_t k = 0; k < count; k++)
            if (!is_in_list(O2_ORDER, passes[k].name))
                return text_format("%s is not in O2_ORDER", passes[k].name);
        return unit_check(unit, O2_ORDER, "simplify", &changed);
    }
    char *list = shuffled_passes(unit);
    char *failure = unit_check(unit, list, "simplify", &changed);
    free(list);
    return failure;
}

/* the pass alone, and on what a few others have tidied: on the fixed units, one after the other until it has changed
   something, then on two of the run's own */
char *judge_pass(void *, const Instance &instance)
{
    const char *pass = instance.value("pass");
    char *list = text_format(
        "canon,%s,slot-copies,promote,join-blocks,simplify,vectorize,%s", pass,
        pass);
    char *failure = nullptr;
    int changed = 0;

    for (int k = 0; !failure && !changed && k < UNITS_MOST; k++)
        failure = unit_check(k, list, pass, &changed);
    if (!failure && !changed)
        failure = text_format("%s changed none of %d functions", pass,
                              UNITS_MOST * FUNCTIONS);
    for (int k = 0; !failure && first_unit() && k < 2; k++)
        failure = unit_check(first_unit() + k, list, pass, &changed);
    free(list);
    return failure;
}

char *judge_random(void *context, const Instance &instance)
{
    if (*instance.value("pass"))
        return judge_pass(context, instance);
    return judge_order(context, instance);
}

int run_random(const Host &, const Options &o)
{
    int units = 4;
    if (o.full)
        units = 100;
    Collector collector;
    common::vector<const char *> numbers, names;
    uint32_t count = 0;
    const vir::PassInfo *passes = vir::pass_list(&count);
    for (int i = 0; i < units; i++)
        numbers.push_back(text_format("%lld", first_unit() + i));
    for (uint32_t k = 0; k < count; k++)
        if (!is_unreached(passes[k].name))
            names.push_back(passes[k].name);
    constexpr std::array<const char *, 2> orders = {"O2", "shuffled"};
    collector.test("random")
        .parametrize("order", orders.data(), static_cast<int>(orders.size()))
        .parametrize("unit", numbers.data(), static_cast<int>(numbers.size()));
    collector.test("alone").parametrize("pass", names.data(),
                                        static_cast<int>(names.size()));
    return collector_run("vir-random", collector, judge_random, nullptr, o,
                         true);
}

Suite random_suite = {
    .name = "vir-random",
    .covers = "src/vir",
    .about = "random functions run the same before and after every pass "
             "(--full: more of them; VTEST_SEED=N: others)",
    .run = run_random};
SuiteRegistration random_registration(&random_suite);

} // namespace

} // namespace vtest_suite
