/*
 * Collectors: a check suite declares tests with parameters, and collection expands them into cases (SEP-3 S2).
 *
 *   void collect(Collector &c)
 *   {
 *       Test &t = c.test("standard-transition");
 *       t.parametrize("kind", {"complex", "range"});      // independent axes form a product
 *       t.parametrize("target", {"x64", "a64"});
 *       t.row("legacy", {{"kind", "range"}, {"target", "x64"}});   // a named row binds correlated values
 *       t.exclude({{"kind", "complex"}, {"target", "a64"}}, "no complex on a64 yet");   // listed as dropped, with why
 *   }
 *
 * The cases are `standard-transition[kind=complex,target=x64]` (axes in declaration order) and
 * `standard-transition[legacy]`; -k, --failed and the run archive see those ids.  The judge gets the Instance and reads
 * the bound values by axis name.  An unbound axis, a repeated axis or a value that is not declared is a collection
 * error (exit 2).  `vtest SUITE --collect-only` prints the expansion of each test before the cases.
 */
#ifndef VCC_BIN_VTEST_COLLECTOR_H
#define VCC_BIN_VTEST_COLLECTOR_H

#include "check.h"
#include "fixture.h"
#include <initializer_list>
#include <stdio.h>

namespace vtest_suite
{

struct Binding {
    const char *axis;
    const char *value;
};

struct Instance {
    const char *id = nullptr;   /* the case's name */
    const char *test = nullptr; /* the declared test */
    int index =
        0; /* its position among the collected cases (unique: a name for scratch files) */
    Array<Binding> bindings;
    /* the fixtures of the test, set up for this case (null when it uses none) */
    FixtureFrame *fixtures = nullptr;
    template <class T> T &get(FixtureRef<T> ref) const
    {
        return fixtures->get(ref);
    }
    /* the value bound to AXIS; "" when the test has no such axis (a judge's bug: VBUG-style failure is the judge's) */
    const char *value(const char *axis) const;
};

class Collector;
using InstanceJudge = char *(*)(void *context, const Instance &instance);

class Test
{
  public:
    explicit Test(const char *name) : name_(name)
    {
    }
    Test &parametrize(const char *axis,
                      std::initializer_list<const char *> values);
    /* the same for values computed at collection (a count of generated cases): VALUES[0..COUNT) */
    Test &parametrize(const char *axis, const char *const *values, int count);
    Test &row(const char *name, std::initializer_list<Binding> bindings);
    Test &exclude(std::initializer_list<Binding> bindings, const char *why);
    /* the fixtures its cases need (and, through them, theirs): see fixture.h */
    Test &uses(std::initializer_list<FixtureAny> fixtures);

  private:
    friend class Collector;
    friend int collector_run(const char *, Collector &, InstanceJudge, void *,
                             const Options &, bool);
    struct Axis {
        const char *name = nullptr;
        Array<const char *> values = {};
    };
    struct Row {
        const char *name = nullptr;
        Array<Binding> bindings = {};
    };
    struct Exclusion {
        Array<Binding> bindings = {};
        const char *why = nullptr;
    };
    const char *name_ = nullptr;
    Array<Axis> axes_ = {};
    Array<Row> rows_ = {};
    Array<Exclusion> exclusions_ = {};
    Array<int> uses_ = {};
};

class Collector
{
  public:
    Test &test(const char *name);
    /* a case the suite does not collect, with why ("name: reason"): listed as dropped */
    void drop(const char *why)
    {
        suite_drops_.add() = text_dup(why);
    }
    FixtureSet &fixtures()
    {
        return fixtures_;
    }
    /* the instances of every test, in declaration order, the product's last axis varying fastest; excluded ones go to
       `dropped` as "id: why"; exits with 2 and a message on a collection error */
    void expand(Array<Instance> *instances, Array<char *> *dropped);
    /* one line per test: "name: 2 x 2 + 1 row = 5 cases, 1 excluded" */
    void describe(FILE *out);

  private:
    Array<Test *> tests_ = {};
    Array<char *> suite_drops_ = {};
    FixtureSet fixtures_ = {};
    friend int collector_run(const char *, Collector &, InstanceJudge, void *,
                             const Options &, bool);
};

/* a suite whose cases are a list of names (`cases->names`, judged by position, `skipped` dropped): each name is a test of
   its own, so the cases go through the collector like any other (the same ids, `--collect-only`, fixtures to be added);
   the cases are `cases->judge(cases->context, index)` as before */
int collector_run_cases(CheckCases *list, const Options &o);

/* collect and run: the suite's `run` function builds a Collector and calls this */
int collector_run(const char *suite, Collector &collector, InstanceJudge judge,
                  void *context, const Options &o, bool forked = false);

} // namespace vtest_suite

#endif
