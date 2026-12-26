/*
 * The sema2-inventory suite: the refusal inventory (sema2-inventory.h) on made-up diagnostics, so that it does not
 * change with what sema2 refuses.
 */
#include "check.h"
#include "collector.h"
#include "sema2-inventory.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

/* two units with a header in common (this directory's suite.h), which one of them reaches through another
   spelling; CHECKOUT is the checkout */
constexpr const char *first_unit =
    "In file included from a.cpp:1:\n"
    "suite.h:3:5: error: vcc does not analyse this yet [temp.dep]\n"
    "CHECKOUT/t/a.cpp:7:9: error: vcc does not analyse an [x] yet "
    "[expr.new]\n"
    "CHECKOUT/t/a.cpp:8:1: error: use of undeclared identifier 'y'\n";
constexpr const char *second_unit =
    "../vtest/./suite.h:3:5: error: vcc does not analyse this yet "
    "[temp.dep]\n";
constexpr const char *line_marker_unit =
    "no/such.cpp:2:1: error: vcc does not analyse this yet [temp.dep]\n";

const char *checkout = nullptr;

/* TEXT with CHECKOUT replaced */
char *in_checkout(const char *text)
{
    char *out = text_dup("");
    while (const char *at = strstr(text, "CHECKOUT")) {
        out = text_format("%s%.*s%s", out, static_cast<int>(at - text), text,
                          checkout);
        text = at + strlen("CHECKOUT");
    }
    return text_format("%s%s", out, text);
}

void read_in_vtest(const char *text, common::vector<Refusal> *out)
{
    refusals_read(in_checkout(text), in_checkout("CHECKOUT/src/bin/vtest"),
                  checkout, out);
}

common::vector<const InventoryUnit *> units_make()
{
    common::vector<const InventoryUnit *> units;
    const std::array<const char *, 2> names = {"a", "b"};
    const std::array<const char *, 2> texts = {first_unit, second_unit};
    for (size_t i = 0; i < names.size(); i++) {
        auto *u =
            static_cast<InventoryUnit *>(calloc(1, sizeof(InventoryUnit)));
        u->name = names[i];
        u->program = names[i];
        read_in_vtest(texts[i], &u->refusals);
        u->status = unit_status(1, texts[i], !u->refusals.empty());
        units.push_back(u);
    }
    return units;
}

char *collects()
{
    common::vector<const InventoryUnit *> units = units_make();
    const common::vector<Refusal> &a = units[0]->refusals;
    if (std::ssize(a) != 2 || std::ssize(units[1]->refusals) != 1)
        return text_format("%d and %d refusals", static_cast<int>(a.size()),
                           static_cast<int>(units[1]->refusals.size()));
    const Refusal &header = a[0];
    if (strcmp(header.file, "src/bin/vtest/suite.h") || header.line != 3 ||
        header.column != 5 || strcmp(header.subclause, "temp.dep") ||
        strcmp(header.description, "this"))
        return text_format("header: %s:%d:%d [%s] %s", header.file, header.line,
                           header.column, header.subclause, header.description);
    if (strcmp(units[1]->refusals[0].file, header.file))
        return text_format("two names of one header: %s",
                           units[1]->refusals[0].file);
    if (strcmp(a[1].file, "t/a.cpp") || strcmp(a[1].description, "an [x]"))
        return text_format("own file: %s, %s", a[1].file, a[1].description);
    common::vector<Refusal> marked;
    read_in_vtest(line_marker_unit, &marked);
    if (std::ssize(marked) != 1 || strcmp(marked[0].file, "no/such.cpp"))
        return text_dup("a #line name is not kept as written");
    return nullptr;
}

/* the header's site, seen by both programs, comes first; the order of the units changes nothing */
char *ranks()
{
    common::vector<const InventoryUnit *> units = units_make();
    char *report = inventory_report(inventory_rows("sema2", units), 0);
    const char *header =
        strstr(report, "      2        2  src/bin/vtest/suite.h:3:5");
    const char *own = strstr(report, "      1        1  t/a.cpp:7:9");
    if (!header || !own || own < header)
        return text_format("ranking:\n%s", report);
    if (!strstr(report, "3 occurrences at 2 distinct sites in 2 subclauses"))
        return text_format("totals:\n%s", report);
    std::swap(units[0], units[1]);
    char *reversed = inventory_report(inventory_rows("sema2", units), 0);
    if (strcmp(report, reversed))
        return text_format("depends on order:\n%s", reversed);
    return nullptr;
}

char *keeps_internal_failures()
{
    const char *text =
        "a.cpp:1:1: error: vcc does not analyse this yet [temp.dep]\n";
    if (unit_status(139, text, true) != UnitStatus::Internal)
        return text_dup("a signal after a refusal is not an internal failure");
    if (unit_status(1, "x: error: y (compiling a.cpp)\n", true) !=
        UnitStatus::Internal)
        return text_dup("a failed check after a refusal is not one");
    return nullptr;
}

constexpr std::array<const char *, 3> names = {"collects", "ranks",
                                               "keeps-internal-failures"};

char *judge(void *, const Instance &instance)
{
    constexpr std::array<char *(*)(), 3> checks = {collects, ranks,
                                                   keeps_internal_failures};
    return checks[static_cast<size_t>(instance.index)]();
}

int run_inventory(const Host &h, const Options &o)
{
    checkout = h.source_root;
    Collector collector;
    for (const char *name : names)
        collector.test(name);
    return collector_run("sema2-inventory", collector, judge, nullptr, o,
                         false);
}

Suite inventory_suite = {.name = "sema2-inventory",
                         .covers = "src/bin/vtest/sema2-inventory.cpp",
                         .about = "the refusal inventory of the sema2 suites",
                         .run = run_inventory};
SuiteRegistration inventory_registration(&inventory_suite);

} // namespace

} // namespace vtest_suite
