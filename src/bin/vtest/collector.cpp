#include "collector.h"
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

[[noreturn]] void collection_error(const char *test, const char *what)
{
    fprintf(stderr, "vtest: collection error in test %s: %s\n", test, what);
    exit(2);
}

bool matches(const Array<Binding> &have, const Array<Binding> &pattern)
{
    bool all = true;
    for (const Binding &p : pattern) {
        bool found = false;
        for (const Binding &h : have)
            if (!strcmp(h.axis, p.axis) && !strcmp(h.value, p.value))
                found = true;
        if (!found)
            all = false;
    }
    return all;
}

} // namespace

const char *Instance::value(const char *axis) const
{
    const char *found = "";
    for (const Binding &b : bindings)
        if (!strcmp(b.axis, axis))
            found = b.value;
    return found;
}

Test &Test::parametrize(const char *axis, const char *const *values, int count)
{
    for (const Axis &a : axes_)
        if (!strcmp(a.name, axis))
            collection_error(name_,
                             text_format("axis %s is declared twice", axis));
    if (count <= 0)
        collection_error(name_, text_format("axis %s has no values", axis));
    Axis &a = axes_.add();
    a.name = axis;
    for (int i = 0; i < count; i++)
        a.values.add() = values[i];
    return *this;
}

Test &Test::parametrize(const char *axis,
                        std::initializer_list<const char *> values)
{
    for (const Axis &a : axes_)
        if (!strcmp(a.name, axis))
            collection_error(name_,
                             text_format("axis %s is declared twice", axis));
    if (values.size() == 0)
        collection_error(name_, text_format("axis %s has no values", axis));
    Axis &a = axes_.add();
    a.name = axis;
    for (const char *v : values)
        a.values.add() = v;
    return *this;
}

Test &Test::uses(std::initializer_list<FixtureAny> fixtures)
{
    for (FixtureAny f : fixtures)
        uses_.add() = f.slot;
    return *this;
}

Test &Test::row(const char *name, std::initializer_list<Binding> bindings)
{
    Row &r = rows_.add();
    r.name = name;
    for (const Binding &b : bindings)
        r.bindings.add() = b;
    return *this;
}

Test &Test::exclude(std::initializer_list<Binding> bindings, const char *why)
{
    Exclusion &e = exclusions_.add();
    for (const Binding &b : bindings)
        e.bindings.add() = b;
    e.why = why;
    return *this;
}

Test &Collector::test(const char *name)
{
    for (Test *t : tests_)
        if (!strcmp(t->name_, name))
            collection_error(name, "declared twice");
    Test *t = new (malloc(sizeof(Test)))
        Test(name); // (no C++ runtime: placement new, never freed)
    tests_.add() = t;
    return *t;
}

void Collector::expand(Array<Instance> *instances, Array<char *> *dropped)
{
    for (char *why : suite_drops_)
        dropped->add() = why;
    for (Test *t : tests_) {
        /* a row binds every axis, each to a declared value */
        for (const Test::Row &r : t->rows_) {
            for (const Test::Axis &a : t->axes_) {
                const char *bound = nullptr;
                for (const Binding &b : r.bindings)
                    if (!strcmp(b.axis, a.name)) {
                        if (bound)
                            collection_error(
                                t->name_, text_format("row %s binds %s twice",
                                                      r.name, a.name));
                        bound = b.value;
                    }
                if (!bound)
                    collection_error(
                        t->name_, text_format("row %s leaves axis %s unbound",
                                              r.name, a.name));
                bool declared = false;
                for (const char *v : a.values)
                    if (!strcmp(v, bound))
                        declared = true;
                if (!declared)
                    collection_error(
                        t->name_,
                        text_format(
                            "row %s binds %s to %s, which is not declared",
                            r.name, a.name, bound));
            }
            for (const Binding &b : r.bindings) {
                bool known = false;
                for (const Test::Axis &a : t->axes_)
                    if (!strcmp(a.name, b.axis))
                        known = true;
                if (!known)
                    collection_error(
                        t->name_,
                        text_format("row %s binds the unknown axis %s", r.name,
                                    b.axis));
            }
        }
        if (t->axes_.n == 0 && t->rows_.n == 0) {
            /* a test with no parameters is one case, named as the test */
            Instance inst;
            inst.test = t->name_;
            inst.id = t->name_;
            instances->add() = inst;
            continue;
        }
        /* the product: an odometer over the axes, the last one fastest */
        auto n = static_cast<size_t>(t->axes_.n);
        Array<int> position;
        for (size_t i = 0; i < n; i++)
            position.add() = 0;
        bool more = n > 0 || t->rows_.n == 0;
        if (n == 0 && t->rows_.n == 0)
            more = false;
        while (more) {
            Instance inst;
            inst.test = t->name_;
            char *id = text_format("%s[", t->name_);
            for (size_t i = 0; i < n; i++) {
                const Test::Axis &a = t->axes_[static_cast<int>(i)];
                const char *v = a.values[position[static_cast<int>(i)]];
                inst.bindings.add() = {.axis = a.name, .value = v};
                if (i)
                    id = text_format("%s,", id);
                id = text_format("%s%s=%s", id, a.name, v);
            }
            id = text_format("%s]", id);
            inst.id = id;
            const char *why = nullptr;
            for (const Test::Exclusion &e : t->exclusions_)
                if (matches(inst.bindings, e.bindings))
                    why = e.why;
            if (why)
                dropped->add() = text_format("%s: %s", id, why);
            else
                instances->add() = inst;
            size_t k = n;
            more = false;
            while (k > 0) {
                k--;
                int &p = position[static_cast<int>(k)];
                if (++p < t->axes_[static_cast<int>(k)].values.n) {
                    more = true;
                    break;
                }
                p = 0;
            }
        }
        for (const Test::Row &r : t->rows_) {
            Instance inst;
            inst.test = t->name_;
            inst.id = text_format("%s[%s]", t->name_, r.name);
            for (const Binding &b : r.bindings)
                inst.bindings.add() = b;
            const char *why = nullptr;
            for (const Test::Exclusion &e : t->exclusions_)
                if (matches(inst.bindings, e.bindings))
                    why = e.why;
            if (why)
                dropped->add() = text_format("%s: %s", inst.id, why);
            else
                instances->add() = inst;
        }
    }
}

void Collector::describe(FILE *out)
{
    for (Test *t : tests_) {
        int product = 1;
        char *shape = text_dup("");
        for (int i = 0; i < t->axes_.n; i++) {
            product *= t->axes_[i].values.n;
            if (i)
                shape = text_format("%s x ", shape);
            shape = text_format("%s%d", shape, t->axes_[i].values.n);
        }
        if (!t->axes_.n) {
            product = 0;
            shape = text_dup("0");
            if (!t->rows_.n) {
                product = 1;
                shape = text_dup("1");
            }
        }
        fprintf(out, "%s: %s", t->name_, shape);
        if (t->rows_.n)
            fprintf(out, " + %d row%s", t->rows_.n,
                    choose_text(t->rows_.n == 1, "", "s"));
        fprintf(out, " = %d cases", product + t->rows_.n);
        if (t->exclusions_.n)
            fprintf(out, ", %d exclusion%s", t->exclusions_.n,
                    choose_text(t->exclusions_.n == 1, "", "s"));
        fputc('\n', out);
    }
}

namespace
{

struct Run {
    Array<Instance> instances;
    InstanceJudge judge = nullptr;
    void *context = nullptr;
    FixtureRun *fixtures = nullptr;
    Array<bool *>
        needed; /* per instance: the fixtures its test needs, with theirs (null: none) */
};

Run run;
CheckCases cases;

char *judge_index(void *context, int index)
{
    Run *current = static_cast<Run *>(context);
    Instance &instance = current->instances[index];
    bool *needed = current->needed[index];
    if (!needed)
        return current->judge(current->context, instance);
    FixtureFrame frame = {};
    char *why = nullptr;
    if (!current->fixtures->case_up(needed, &frame, &why))
        return error(why);
    instance.fixtures = &frame;
    char *verdict = current->judge(current->context, instance);
    instance.fixtures = nullptr;
    current->fixtures->case_down(needed, &frame);
    return verdict;
}

} // namespace

namespace
{
struct IndexedRun {
    CheckCases *cases = nullptr;
};

const Array<char *> *carried_skips =
    nullptr; /* the dropped cases of the suite being run through collector_run_cases */

char *judge_by_position(void *context, const Instance &instance)
{
    CheckCases *list = static_cast<IndexedRun *>(context)->cases;
    return list->judge(list->context, instance.index);
}
} // namespace

int collector_run_cases(CheckCases *list, const Options &o)
{
    Collector collector;
    for (const char *name : list->names)
        collector.test(name);
    IndexedRun indexed;
    indexed.cases = list;
    /* (the collector lists the cases and drops the ones the suite dropped, then runs them as the suite did) */
    carried_skips = &list->skipped;
    int status = collector_run(list->suite, collector, judge_by_position,
                               &indexed, o, list->forked);
    carried_skips = nullptr;
    return status;
}

int collector_run(const char *suite, Collector &collector, InstanceJudge judge,
                  void *context, const Options &o, bool forked)
{
    Array<char *> dropped;
    collector.expand(&run.instances, &dropped);
    if (o.list && !carried_skips) /* (a list of names has nothing to expand) */
        collector.describe(stdout);
    run.judge = judge;
    run.context = context;
    cases.suite = suite;
    for (int k = 0; k < run.instances.n; k++) {
        run.instances[k].index = k;
        cases.names.add() = text_dup(run.instances[k].id);
    }
    for (char *d : dropped)
        cases.skipped.add() = d;
    if (carried_skips)
        for (char *d : *carried_skips)
            cases.skipped.add() = d;
    cases.judge = judge_index;
    cases.context = &run;
    cases.forked = forked;
    int slots = collector.fixtures_.count();
    auto *wanted = static_cast<bool *>(
        calloc(static_cast<size_t>(slots) + 1, sizeof(bool)));
    for (int k = 0; k < run.instances.n; k++) {
        bool *needed = nullptr;
        for (const Test *t : collector.tests_) {
            if (strcmp(t->name_, run.instances[k].test) || !t->uses_.n)
                continue;
            needed = static_cast<bool *>(
                calloc(static_cast<size_t>(slots) + 1, sizeof(bool)));
            for (int u : t->uses_)
                needed[u] = true;
        }
        if (needed) {
            FixtureRun scan(collector.fixtures_);
            scan.closure(needed);
            if (!o.list && case_selected(o, run.instances[k].id))
                for (int i = 0; i < slots; i++)
                    wanted[i] = wanted[i] || needed[i];
        }
        run.needed.add() = needed;
    }
    FixtureRun fixtures(collector.fixtures_);
    run.fixtures = &fixtures;
    fixtures.suite_up(wanted);
    int status = check_run(&cases, o);
    fixtures.suite_down();
    return status;
}

} // namespace vtest_suite
