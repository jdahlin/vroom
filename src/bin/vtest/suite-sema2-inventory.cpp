/*
 * The sema2-inventory suite checks the report on synthetic diagnostics
 * and verifies byte accounting on small translation units.
 */
#include "check.h"
#include "collector.h"
#include "sema2-inventory.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

namespace vtest_suite
{

namespace
{

/* two units with a header in common (this directory's suite.h), which one of them reaches through another
   spelling; CHECKOUT is the checkout */
constexpr const char *first_unit =
    "In file included from a.cpp:1:\n"
    "suite.h:3:5: error: -fsema2 does not analyse this yet [temp.dep]\n"
    "CHECKOUT/t/a.cpp:7:9: error: -fsema2 does not analyse an [x] yet "
    "[expr.new]\n"
    "CHECKOUT/t/a.cpp:8:1: error: use of undeclared identifier 'y'\n";
constexpr const char *second_unit =
    "../vtest/./suite.h:3:5: error: -fsema2 does not analyse this yet "
    "[temp.dep]\n";
constexpr const char *line_marker_unit =
    "no/such.cpp:2:1: error: -fsema2 does not analyse this yet [temp.dep]\n";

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

void read_in_vtest(const char *text, Array<Refusal> *out)
{
    refusals_read(in_checkout(text), in_checkout("CHECKOUT/src/bin/vtest"),
                  checkout, out);
}

Array<const InventoryUnit *> units_make()
{
    Array<const InventoryUnit *> units;
    const std::array<const char *, 2> names = {"a", "b"};
    const std::array<const char *, 2> texts = {first_unit, second_unit};
    for (size_t i = 0; i < names.size(); i++) {
        auto *u =
            static_cast<InventoryUnit *>(calloc(1, sizeof(InventoryUnit)));
        u->name = names[i];
        u->program = names[i];
        read_in_vtest(texts[i], &u->refusals);
        u->status = unit_status(1, texts[i], u->refusals.n != 0);
        units.add() = u;
    }
    return units;
}

char *collects()
{
    Array<const InventoryUnit *> units = units_make();
    const Array<Refusal> &a = units.v[0]->refusals;
    if (a.n != 2 || units.v[1]->refusals.n != 1)
        return text_format("%d and %d refusals", a.n, units.v[1]->refusals.n);
    const Refusal &header = a[0];
    if (strcmp(header.file, "src/bin/vtest/suite.h") || header.line != 3 ||
        header.column != 5 || strcmp(header.subclause, "temp.dep") ||
        strcmp(header.description, "this"))
        return text_format("header: %s:%d:%d [%s] %s", header.file, header.line,
                           header.column, header.subclause, header.description);
    if (strcmp(units.v[1]->refusals[0].file, header.file))
        return text_format("two names of one header: %s",
                           units.v[1]->refusals[0].file);
    if (strcmp(a[1].file, "t/a.cpp") || strcmp(a[1].description, "an [x]"))
        return text_format("own file: %s, %s", a[1].file, a[1].description);
    Array<Refusal> marked;
    read_in_vtest(line_marker_unit, &marked);
    if (marked.n != 1 || strcmp(marked[0].file, "no/such.cpp"))
        return text_dup("a #line name is not kept as written");
    return nullptr;
}

/* the header's site, seen by both programs, comes first; the order of the units changes nothing */
char *ranks()
{
    Array<const InventoryUnit *> units = units_make();
    char *report = inventory_report(inventory_rows("sema2", units), 0);
    const char *header =
        strstr(report, "      2        2  src/bin/vtest/suite.h:3:5");
    const char *own = strstr(report, "      1        1  t/a.cpp:7:9");
    if (!header || !own || own < header)
        return text_format("ranking:\n%s", report);
    if (!strstr(report, "3 occurrences at 2 distinct sites in 2 subclauses"))
        return text_format("totals:\n%s", report);
    std::swap(units.v[0], units.v[1]);
    char *reversed = inventory_report(inventory_rows("sema2", units), 0);
    if (strcmp(report, reversed))
        return text_format("depends on order:\n%s", reversed);
    return nullptr;
}

char *keeps_internal_failures()
{
    const char *text =
        "a.cpp:1:1: error: -fsema2 does not analyse this yet [temp.dep]\n";
    if (unit_status(139, text, true) != UnitStatus::Internal)
        return text_dup("a signal after a refusal is not an internal failure");
    if (unit_status(1, "x: error: y (compiling a.cpp)\n", true) !=
        UnitStatus::Internal)
        return text_dup("a failed check after a refusal is not one");
    return nullptr;
}

char *byte_records()
{
    InventoryUnit unit;
    unit.name = "unit";
    unit.program = "program";
    bytes_read("sema2-bytes:\t10\t6\t3\t2\t1\t4\ta.cpp\n"
               "sema2-bytes:\tbad\t6\t3\t2\t1\t4\tb.cpp\n"
               "sema2-bytes:\t9\t5\t3\t1\t1\t4\theader.h",
               &unit.byte_rows);
    Array<const InventoryUnit *> units;
    units.add() = &unit;
    const char *expected = "unit\tprogram\t10\t6\t3\t2\t1\t4\ta.cpp\n"
                           "unit\tprogram\t9\t5\t3\t1\t1\t4\theader.h\n";
    if (unit.byte_rows.n != 2 || strcmp(bytes_rows(units), expected))
        return text_dup("incorrect byte records");
    return nullptr;
}

char *byte_coverage()
{
    mkdir("build", 0777);
    const char *path = "build/sema2-inventory-bytes.cpp";
    struct Case {
        const char *source;
        int status;
        const char *counts;
    };
    constexpr Case cases[] = {
        {"", 0, "0\t0\t0\t0\t0\t0"},
        {"int x = 1; // note\n", 0, "19\t7\t7\t0\t0\t12"},
        {"const char *str=\"a\" \"bc\";\n", 0, "26\t22\t22\t0\t0\t4"},
        {"#define F(x) x + x\nint z = F(123);\n", 0, "35\t6\t6\t0\t0\t29"},
        {"int y = missing;\n", 1, "17\t13\t13\t7\t0\t4"},
        {"int x = ; int y;\n", 1, "17\t11\t5\t1\t5\t6"},
    };
    for (const Case &test : cases) {
        FILE *f = fopen(path, "wb");
        if (!f)
            return text_dup("cannot create the byte coverage input");
        fputs(test.source, f);
        if (fclose(f))
            return text_dup("cannot write the byte coverage input");
        std::array<char *, 5> args = {
            text_dup("-std=c++20"), text_dup("-fsyntax-only"),
            text_dup("-fsema2"), text_dup("-fcxx-sema2-byte-coverage"),
            text_dup(path)};
        char *diagnostics = nullptr;
        int status = compile_capture(
            nullptr, args.data(), static_cast<int>(args.size()), &diagnostics);
        for (char *arg : args)
            free(arg);
        Array<char *> rows;
        bytes_read(diagnostics, &rows);
        if (status != test.status || rows.n != 1 ||
            strncmp(rows.v[0], test.counts, strlen(test.counts)) ||
            rows.v[0][strlen(test.counts)] != '\t')
            return text_format("expected %s for %s, got %s", test.counts,
                               test.source, diagnostics ? diagnostics : "");
    }
    return nullptr;
}

char *token_ranking()
{
    InventoryUnit unit;
    unit.name = unit.program = "test";
    gaps_read("sema2-gap:\talpha\t4\t4\t10\th.h\n"
              "sema2-gap:\talpha\t4\t6\t12\th.h\n"
              "sema2-gap:\talpha\t4\t4\t10\th.h\n"
              "sema2-gap:\tbeta\t0\t0\t5\ta.cpp\n"
              "sema2-gap:\tbeta\t0\t0\t4\tb.cpp\n",
              checkout, checkout, &unit.gaps);
    unit.status = UnitStatus::Refused;
    Array<const InventoryUnit *> units;
    units.add() = &unit;
    for (int i = 0; i < 26; ++i)
        unit.gaps.add() = text_format("tie%02d\t0\t0\t1\tc.cpp", i);
    char *report = inventory_report(inventory_rows("sema2", units), 0);
    const char *a = strstr(report, "8      1  alpha  h.h@4");
    const char *b = strstr(report, "9      2  beta  a.cpp@0");
    if (!a || !b || b > a || !strstr(report, "tie22 ") ||
        strstr(report, "tie23 "))
        return text_format("incorrect potential unlock ranking:\n%s", report);
    return nullptr;
}

constexpr std::array<const char *, 6> names = {
    "collects",     "ranks",         "keeps-internal-failures",
    "byte-records", "byte-coverage", "token-ranking"};

char *judge(void *, const Instance &instance)
{
    constexpr std::array<char *(*)(), 6> checks = {
        collects,     ranks,         keeps_internal_failures,
        byte_records, byte_coverage, token_ranking};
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
