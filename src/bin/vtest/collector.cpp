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
        /* the product: an odometer over the axes, the last one fastest */
        size_t n = static_cast<size_t>(t->axes_.n);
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
    InstanceJudge judge;
    void *context;
};

Run run;
CheckCases cases;

char *judge_index(void *context, int index)
{
    Run *current = static_cast<Run *>(context);
    return current->judge(current->context, current->instances[index]);
}

} // namespace

int collector_run(const char *suite, Collector &collector, InstanceJudge judge,
                  void *context, const Options &o, bool forked)
{
    Array<char *> dropped;
    collector.expand(&run.instances, &dropped);
    if (o.list)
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
    cases.judge = judge_index;
    cases.context = &run;
    cases.forked = forked;
    return check_run(&cases, o);
}

} // namespace vtest_suite
