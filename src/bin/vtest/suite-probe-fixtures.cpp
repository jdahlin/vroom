/*
 * The probe-fixtures suite: fixtures with a dependency, both scopes, a setup that fails and a case that fails after its
 * fixtures are up; every setup and teardown prints `fixture-event: up|down NAME`.  A child of s1-acceptance; `vtest`
 * leaves it out.
 */
#include "collector.h"
#include <stdio.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

struct Base {
    int made;
};
struct Chain {
    int made;
    int base_seen;
};
struct Broken {
    int made;
};

FixtureRef<Base> base_ref;
FixtureRef<Chain> chain_ref;

const char *base_up(FixtureFrame &, Base &b)
{
    printf("fixture-event: up base\n");
    b.made = 7;
    return nullptr;
}
void base_down(Base &)
{
    printf("fixture-event: down base\n");
}
const char *chain_up(FixtureFrame &f, Chain &c)
{
    printf("fixture-event: up chain\n");
    c.made = 1;
    c.base_seen = f.get(base_ref).made;
    return nullptr;
}
void chain_down(Chain &)
{
    printf("fixture-event: down chain\n");
}
const char *broken_up(FixtureFrame &, Broken &)
{
    return "no such tool on this host";
}

char *judge(void *, const Instance &i)
{
    if (!strncmp(i.id, "reads-base", 10)) {
        if (i.get(base_ref).made != 7)
            return text_dup("base is not made");
        return nullptr;
    }
    if (!strncmp(i.id, "plain", 5)) {
        const Chain &c = i.get(chain_ref);
        if (c.made != 1 || c.base_seen != 7)
            return text_dup("chain did not see base");
        return nullptr;
    }
    if (!strcmp(i.id, "fails-late"))
        return text_dup("fails after its fixtures are up");
    return text_format("judge reached for %s", i.id);
}

int run_suite(const Host &, const Options &o)
{
    Collector collector;
    FixtureSet &set = collector.fixtures();
    base_ref = set.add<Base, base_up, base_down>("base", FixtureSuite);
    chain_ref =
        set.add<Chain, chain_up, chain_down>("chain", FixtureCase, {base_ref});
    auto broken =
        set.add<Broken, broken_up>("broken", FixtureSuite, {base_ref});
    collector.test("plain").parametrize("n", {"1", "2"}).uses({chain_ref});
    collector.test("reads-base").uses({base_ref});
    collector.test("fails-late").uses({chain_ref});
    collector.test("needs-broken").uses({broken});
    return collector_run("probe-fixtures", collector, judge, nullptr, o);
}

Suite fixtures_suite = {
    .name = "probe-fixtures",
    .about = "child of s1-acceptance: fixtures, their order, a failed setup",
    .run = run_suite,
    .probe = true};
SuiteRegistration registration(&fixtures_suite);

} // namespace

} // namespace vtest_suite
