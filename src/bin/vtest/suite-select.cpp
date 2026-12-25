/*
 * The select suite: `-k EXPRESSION` is pytest's (and, or, not, parentheses, case-insensitive substrings of the
 * case id).  A table of expressions against ids, and of expressions that must be refused.
 */
#include "collector.h"
#include <array>
#include <string.h>

namespace vtest_suite
{

namespace
{

struct Row {
    const char *expression;
    const char *id;
    bool selected;
};

constexpr std::array<Row, 17> rows = {{
    {.expression = "", .id = "case[n=1]", .selected = true},
    {.expression = "case", .id = "Case[n=1]", .selected = true},
    {.expression = "CASE", .id = "case[n=1]", .selected = true},
    {.expression = "n=1", .id = "case[n=1]", .selected = true},
    {.expression = "n=2", .id = "case[n=1]", .selected = false},
    {.expression = "a and b", .id = "ab", .selected = true},
    {.expression = "a and c", .id = "ab", .selected = false},
    {.expression = "a or c", .id = "ab", .selected = true},
    {.expression = "c or d", .id = "ab", .selected = false},
    {.expression = "not a", .id = "ab", .selected = false},
    {.expression = "not c", .id = "ab", .selected = true},
    {.expression = "a and not b", .id = "ab", .selected = false},
    {.expression = "(a or c) and b", .id = "ab", .selected = true},
    {.expression = "a or c and d",
     .id = "ab",
     .selected = true}, /* and binds tighter than or */
    {.expression = "not (a and b)", .id = "ab", .selected = false},
    {.expression = "not not a", .id = "ab", .selected = true},
    {.expression = "vector[kind=x]",
     .id = "t[vector[kind=x]",
     .selected = true},
}};

constexpr std::array<const char *, 6> refused = {"a and", "(a",  "a)",
                                                 "or a",  "not", "a b"};

char *judge(void *, const Instance &)
{
    for (const Row &r : rows) {
        if (select_error(r.expression))
            return text_format("-k '%s' is refused: %s", r.expression,
                               select_error(r.expression));
        if (select_matches(r.expression, r.id) != r.selected)
            return text_format("-k '%s' on %s: selection should be %d",
                               r.expression, r.id, r.selected);
    }
    for (const char *e : refused)
        if (!select_error(e))
            return text_format("-k '%s' should be refused", e);
    return nullptr;
}

int run_suite(const Host &, const Options &o)
{
    Collector collector;
    collector.test("pytest-expressions");
    return collector_run("select", collector, judge, nullptr, o);
}

Suite select_suite = {.name = "select",
                      .about = "-k expressions as pytest's: and, or, not, "
                               "parentheses, case-insensitive substrings",
                      .run = run_suite};
SuiteRegistration select_registration(&select_suite);

} // namespace

} // namespace vtest_suite
