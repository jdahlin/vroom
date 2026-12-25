/*
 * The vir-random suite: random functions (vir-functions.cpp) run in VIR's interpreter before and after each pass that
 * changes them, for every pass there is: each alone, all of them in the order -O2 runs them, and in random orders.
 * vir-slots does the same for the passes on stack slots, with functions that have little else.
 * A failure names the unit or the pass, which rerun it.  --full runs more units; VTEST_SEED=N begins at unit N.
 * A pass that changes none of the functions fails too: it would not be tested.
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

constexpr int FUNCTIONS = 200; /* of a unit */
constexpr int UNITS_MOST =
    40; /* looked through for functions that a pass changes */

/* -O2's order (codegen/vir/pass-table.cpp), without tail-recursion: a call is a stub to the interpreter */
constexpr const char *O2_ORDER =
    "canon,slot-copies,promote,trivial,math-calls,slot-forwarding,dead-stores,"
    "fold-constants,address-sink,delete-loops,unroll,unroll-branches,simplify,"
    "loop-entry-fold,simplify,tested-values,unroll-branches,simplify,join-"
    "blocks,slot-copies,aggregate-copy,vector-constants,vector-elements,slot-"
    "address-loads,slot-forwarding,dead-stores,overwritten-stores,slot-copies,"
    "merge-slot-stores,slot-copies,lane-moves,pair-loads,slot-halves,promote,"
    "trivial,simplify,merge-slot-stores,promote,simplify,vector-constants,dead-"
    "stores,null-checks,narrow-parameters,simplify,switch-values,condition-"
    "merge,thread-branches,unread-stores,slot-halves,promote,simplify,if-"
    "conversion,unroll,simplify,unroll,simplify,constant-division,vectorize,"
    "vectorize-rest,hoist-loop-constants,dead-params,join-blocks,lane-moves,"
    "simplify,dead-stores,vector-scalars,float-extremes,loop-pairs,float-pairs,"
    "merge-stores,pair-stores,overwritten-stores,factor-sums,simplify,lane-"
    "moves,lane-division,address-clone,row-offsets,address-offsets,carry-"
    "placement,hoist-loop-loads,hoist-loop-values,wide-stores,pointer-"
    "inductions,loop-bases,induction-offsets,dead-params,hoist-loop-constants,"
    "unroll-two,unroll-counted,address-offsets,hoist-loop-addresses,hoist-loop-"
    "loads,rotate-loops,hoist-loop-loads,hoist-loop-values,loop-carried-loads,"
    "count-down,address-sink,step-compare,increment-sink,float-extremes,pair-"
    "compares,branch-sink,load-sink,rotate-form,wide-products,compact,"
    "redundant-extensions,demanded-bytes,cold-blocks";

/* passes that find nothing in these functions, and what runs them on random ones */
struct Unreached {
    std::string_view pass;
    const char *why = "";
};
constexpr std::array<Unreached, 4> unreached = {{
    {.pass = "compact", .why = "drops what other passes leave: no nop here"},
    {.pass = "tail-recursion", .why = "a call is a stub to the interpreter"},
    {.pass = "slot-halves", .why = "vir-slots"},
    {.pass = "slot-address-loads", .why = "vir-slots"},
}};

bool is_unreached(std::string_view pass)
{
    return std::ranges::find(unreached, pass, &Unreached::pass) !=
           unreached.end();
}

/* the first unit's number: VTEST_SEED, so that a nightly run has functions of its own */
long long first_unit()
{
    if (const char *e = getenv("VTEST_SEED"))
        return atoll(e);
    return 0;
}

/* unit's functions run before and after each pass of the list: the failure, or null; adds how many `counted` changed */
char *unit_check(long long unit, const char *list, const char *counted,
                 int *changed)
{
    char *text = nullptr, *printed = nullptr;
    size_t size = 0;
    FILE *out = open_memstream(&text, &size);

    functions_begin(out);
    for (int k = 0; k < FUNCTIONS; k++)
        function_write(out, k,
                       static_cast<unsigned long long>(unit) * 1000003ULL +
                           static_cast<unsigned long long>(k) * 7919ULL);
    fclose(out);
    char *failure = nullptr;
    if (virtest_text(
            {"--equiv", "--each", "--passes", list, "--seeds", "3", "unit.vir"},
            text, size, &printed) != 0)
        failure =
            text_format("%.1500s\n%s", printed, function_text(text, printed));
    char *line = text_format("equiv: %s: ", counted);
    for (const char *at = printed; (at = strstr(at, line)); at++)
        *changed += atoi(at + strlen(line));
    free(line);
    free(printed);
    free(text);
    return failure;
}

/* every pass but tail-recursion twice, in an order made of the unit's number (malloc'ed) */
char *shuffled_passes(long long unit)
{
    Random random = {.state = static_cast<unsigned long long>(unit)};
    uint32_t count = 0;
    const vir::PassInfo *passes = vir::pass_list(&count);
    Array<const char *> names;
    for (uint32_t k = 0; k < 2 * count; k++)
        if (strcmp(passes[k % count].name, "tail-recursion") != 0)
            names.add() = passes[k % count].name;
    for (auto k = static_cast<size_t>(names.n); k > 1; k--)
        std::swap(names.v[k - 1], names.v[random.below(k)]);
    char *list = nullptr;
    size_t size = 0;
    FILE *out = open_memstream(&list, &size);
    fputs("canon", out);
    for (int k = 0; k < names.n; k++)
        fprintf(out, ",%s", names.v[k]);
    fclose(out);
    return list;
}

char *judge_order(void *, const Instance &instance)
{
    const long long unit = atoll(instance.value("unit"));
    int changed = 0;

    if (!strcmp(instance.value("order"), "O2"))
        return unit_check(unit, O2_ORDER, "simplify", &changed);
    char *list = shuffled_passes(unit);
    char *failure = unit_check(unit, list, "simplify", &changed);
    free(list);
    return failure;
}

/* the pass alone, and on what a few others have tidied; unit after unit until it has changed something */
char *judge_pass(void *, const Instance &instance)
{
    const char *pass = instance.value("pass");
    char *list = text_format(
        "canon,%s,slot-copies,promote,join-blocks,simplify,vectorize,%s", pass,
        pass);
    char *failure = nullptr;
    int changed = 0;

    for (int k = 0; !failure && !changed && k < UNITS_MOST; k++)
        failure = unit_check(first_unit() + k, list, pass, &changed);
    if (!failure && !changed)
        failure = text_format("%s changed none of %d functions", pass,
                              UNITS_MOST * FUNCTIONS);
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
    Array<const char *> numbers, names;
    uint32_t count = 0;
    const vir::PassInfo *passes = vir::pass_list(&count);
    for (int i = 0; i < units; i++)
        numbers.add() = text_format("%lld", first_unit() + i);
    for (uint32_t k = 0; k < count; k++)
        if (!is_unreached(passes[k].name))
            names.add() = passes[k].name;
    constexpr std::array<const char *, 2> orders = {"O2", "shuffled"};
    collector.test("random")
        .parametrize("order", orders.data(), static_cast<int>(orders.size()))
        .parametrize("unit", numbers.v, numbers.n);
    collector.test("alone").parametrize("pass", names.v, names.n);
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
