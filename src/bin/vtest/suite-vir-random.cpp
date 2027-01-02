/*
 * The vir-random suite: random functions (vir-functions.cpp) run in VIR's interpreter before and after each pass that
 * changes them, for every pass there is: each alone, all of them in the order of the code generator's table
 * (codegen/pass-order.h), and in random orders.
 * vir-slots does the same for the passes on stack slots, with functions that have little else.
 * A failure names the unit or the pass, which rerun it.  --full runs more units; --set vir-random.seed=N begins at unit N.
 * A pass that changes none of the functions fails too, as does a unit most of which was not compared.
 */
#include "check.h"
#include "codegen/pass-order.h"
#include "collector.h"
#include "option.h"
#include "random.h"
#include "vir-functions.h"
#include "virtest-text.h"
#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>

import vir;

namespace vtest_suite
{

namespace
{

constexpr int FUNCTIONS = 200;      /* of a unit */
constexpr int COMPARED_LEAST = 190; /* the rest: too many steps */
constexpr int UNITS_MOST =
    40; /* looked through for functions that a pass changes */

/* passes of the registry that these functions do not test */
struct Unreached {
    std::string_view pass;
    const char *why = "";
};
constexpr std::array<Unreached, 13> unreached = {{
    {.pass = "compact",
     .why = "a function that is read, or that a pass returns, is compact "
            "already; the passes that make nops call its code"},
    {.pass = "separate-loops",
     .why = "no generated loop goes back to its header from two blocks; vir"},
    {.pass = "const-calls", .why = "no function calls floor or its like; vir"},
    {.pass = "byte-order", .why = "no function reverses a value's bytes; vir"},
    {.pass = "fused-chains", .why = "no function has a contracted fma; vir"},
    {.pass = "constant-questions",
     .why = "no function asks: what isconst answers may differ behind a pass; "
            "vir"},
    {.pass = "slot-address-loads", .why = "vir-slots"},
    {.pass = "fill-loops", .why = "no unit declares memset; vcc's fill-loops"},
    {.pass = "unused-allocations", .why = "no function allocates memory"},
    {.pass = "wide-logic",
     .why = "no function joins four bytes side by side; vir, cxx-run's "
            "bytes-joined-with-bytes"},
    {.pass = "slots-around-calls",
     .why = "no generated call is passed a slot alone and seldom made; vir, "
            "cxx-run's slots-around-calls"},
    {.pass = "bit-tests",
     .why = "no generated function shifts a 1 to test a bit; vir, asm-shape"},
    {.pass = "sorted-table",
     .why = "only the compiler knows a constant table's elements, virtest "
            "does not; vcc's and cxx-run's sorted-table-search"},
}};

bool is_unreached(std::string_view pass)
{
    return std::ranges::find(unreached, pass, &Unreached::pass) !=
           unreached.end();
}

OptionSpec seed_option = {.key = "vir-random.seed",
                          .about = "the first unit's number",
                          .minimum = 0,
                          .maximum = 2147483647000000,
                          .initial = "0"};
OptionRegistration seed_option_registration(&seed_option);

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

/* every pass twice, in an order made of the unit's number, and the late ones behind them (malloc'ed) */
char *shuffled_passes(long long unit)
{
    Random random = {.state = static_cast<unsigned long long>(unit)};
    uint32_t count = 0;
    const vir::PassInfo *passes = vir::pass_list(&count);
    common::vector<const char *> names;
    for (uint32_t k = 0; k < 2 * count; k++)
        if (!(passes[k % count].flags & vir::VirPassLate))
            names.push_back(passes[k % count].name);
    for (auto k = size_t{names.size()}; k > 1; k--)
        std::swap(names[k - 1], names[random.below(k)]);
    char *list = nullptr;
    size_t size = 0;
    FILE *out = open_memstream(&list, &size);
    fputs("canon", out);
    for (const char *name : names)
        fprintf(out, ",%s", name);
    for (uint32_t k = 0; k < count; k++)
        if (passes[k].flags & vir::VirPassLate)
            fprintf(out, ",%s", passes[k].name);
    fclose(out);
    return list;
}

/* the passes in the order the code generator's table runs them, behind canon (malloc'ed) */
char *passes_in_order()
{
    common::Owned<common::vector<const vir::PassInfo *>> order;
    codegen::vir_passes_in_order(&order);
    char *list = nullptr;
    size_t size = 0;
    FILE *out = open_memstream(&list, &size);
    fputs("canon", out);
    for (const vir::PassInfo *pass : order)
        fprintf(out, ",%s", pass->name);
    fclose(out);
    return list;
}

char *judge_order(void *, const Instance &instance)
{
    const long long unit = atoll(instance.value("unit"));
    int changed = 0;
    char *list = nullptr;

    if (!strcmp(instance.value("order"), "O2"))
        list = passes_in_order();
    else
        list = shuffled_passes(unit);
    char *failure = unit_check(unit, list, "simplify", &changed);
    free(list);
    return failure;
}

/* the pass alone (a late one not: others follow), and on what a few others have tidied: on the fixed units, one after the other until it has changed
   something, then on two of the run's own */
char *judge_pass(void *, const Instance &instance)
{
    const char *pass = instance.value("pass");
    const char *alone = pass;
    if (vir::pass_find(pass, strlen(pass))->flags & vir::VirPassLate)
        alone = "canon";
    /* (the functions are made in order: a pass in front that puts copies at the end) */
    if (!strcmp(pass, "place-blocks"))
        alone = "thread-branches";
    char *list = text_format(
        "canon,%s,promote,join-blocks,simplify,vectorize,%s", alone, pass);
    char *failure = nullptr;
    int changed = 0;

    for (int k = 0; !failure && !changed && k < UNITS_MOST; k++)
        failure = unit_check(k, list, pass, &changed);
    if (!failure && !changed)
        failure = text_format("%s changed none of %d functions", pass,
                              UNITS_MOST * FUNCTIONS);
    for (int k = 0; !failure && option_int("vir-random.seed") && k < 2; k++)
        failure =
            unit_check(option_int("vir-random.seed") + k, list, pass, &changed);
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
        numbers.push_back(
            text_format("%lld", option_int("vir-random.seed") + i));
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
             "(--full: more of them; --set vir-random.seed=N: others)",
    .run = run_random};
SuiteRegistration random_registration(&random_suite);

} // namespace

} // namespace vtest_suite
