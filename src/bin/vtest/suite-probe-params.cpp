/*
 * The probe-params suite: a collector with a product, a named row, an exclusion and a judge that reports one case
 * UNSUPPORTED.  A child of s1-acceptance; `vtest` leaves it out.
 */
#include "collector.h"
#include <string.h>

namespace vtest_suite
{

namespace
{

char *judge(void *, const Instance &i)
{
    const char *kind = i.value("kind");
    const char *target = i.value("target");
    if (!strcmp(target, "a64") && !strcmp(kind, "range"))
        return unsupported("range on a64 needs hardware this host lacks");
    if (!strcmp(kind, "complex") && !strcmp(target, "x64") &&
        strcmp(i.id, "transition[kind=complex,target=x64]"))
        return text_format("unexpected id %s", i.id);
    if (!strcmp(i.id, "transition[legacy]") && strcmp(kind, "range"))
        return text_dup("the legacy row lost its binding");
    return nullptr;
}

int run_suite(const Host &, const Options &o)
{
    Collector collector;
    Test &t = collector.test("transition");
    t.parametrize("kind", {"complex", "range"});
    t.parametrize("target", {"x64", "a64"});
    t.row("legacy", {{.axis = "kind", .value = "range"},
                     {.axis = "target", .value = "x64"}});
    t.exclude({{.axis = "kind", .value = "complex"},
               {.axis = "target", .value = "a64"}},
              "no complex on a64 yet");
    /* a plain test is excluded by an empty pattern too (it has no bindings to match) */
    collector.test("plain-excluded").exclude({}, "unavailable on this host");
    return collector_run("probe-params", collector, judge, nullptr, o);
}

Suite params_suite = {.name = "probe-params",
                      .about = "child of s1-acceptance: a collector's "
                               "expansion, exclusion and UNSUPPORTED",
                      .run = run_suite,
                      .probe = true};
SuiteRegistration registration(&params_suite);

} // namespace

} // namespace vtest_suite
