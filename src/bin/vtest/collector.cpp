#include "collector.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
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

/* ids must be unique across the product and the rows of a test: replay addresses a case by its id
   (a hash set: the noop suite has 20000 values) */
struct IdSet {
    Array<char *> slots;
    size_t mask = 0;
};

void id_set_make(IdSet *set, size_t expected)
{
    size_t size = 16;
    while (size < 2 * expected)
        size *= 2;
    for (size_t i = 0; i < size; i++)
        set->slots.add() = nullptr;
    set->mask = size - 1;
}

void id_claim(const char *test, IdSet *set, const char *id)
{
    uint64_t h = 1469598103934665603ULL;
    for (const char *p = id; *p; p++)
        h = (h ^ static_cast<unsigned char>(*p)) * 1099511628211ULL;
    for (size_t i = h & set->mask;; i = (i + 1) & set->mask) {
        char *&slot = set->slots[static_cast<int>(i)];
        if (!slot) {
            slot = text_dup(id);
            return;
        }
        if (!strcmp(slot, id))
            collection_error(test, text_format("two cases are named %s", id));
    }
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

Test &Test::source(const char *path)
{
    recipe_.source = path;
    return *this;
}

Test &Test::expectation(const char *path)
{
    recipe_.expectation = path;
    return *this;
}

Test &Test::probe(const ProbeSpec &spec)
{
    OwnedProbe &p = recipe_.probes.add();
    for (const char *a : spec.argv)
        p.argv.add() = text_dup(a);
    p.format = spec.format;
    p.output_file = spec.output_file;
    p.mask_x87_padding = spec.mask_x87_padding;
    p.expectation = spec.expectation;
    p.copy_directory = spec.copy_directory;
    p.render_argument = spec.render_argument;
    p.checks = spec.checks;
    p.skip_if_fails = spec.skip_if_fails;
    p.verify = spec.verify;
    p.section = spec.section;
    p.compare_as_elf = spec.compare_as_elf;
    p.verify_reads_streams = spec.verify_reads_streams;
    p.render = spec.render;
    p.link = spec.link;
    p.error_contains = spec.error_contains;
    return *this;
}

Test &Test::alternative_argument(const char *argument)
{
    recipe_.probes[recipe_.probes.n - 1].alternative.add() = text_dup(argument);
    return *this;
}

Test &Test::probe_argument(const char *argument)
{
    recipe_.probes[recipe_.probes.n - 1].argv.add() = text_dup(argument);
    return *this;
}

Test &Test::native(std::initializer_list<const char *> flags, bool plain_ok)
{
    recipe_.native = true;
    recipe_.plain_ok = plain_ok;
    for (const char *f : flags)
        recipe_.native_flags.add() = f;
    return *this;
}

Test &Test::native_flag(const char *flag)
{
    recipe_.native_flags.add() = flag;
    return *this;
}

Test &Test::compile(const Array<char *> &argv)
{
    recipe_.has_raw = true;
    Recipe::RawCompile &k = recipe_.raw_compiles.add();
    for (char *a : argv)
        k.argv.add() = a;
    return *this;
}

Test &Test::with_runtime()
{
    recipe_.runtime = true;
    return *this;
}

Test &Test::with_cxx_runtime()
{
    recipe_.cxx_runtime = true;
    return *this;
}

Test &Test::symbols(const char *path)
{
    recipe_.symbols = path;
    return *this;
}

Test &Test::native_source(const Array<char *> &flags, const char *path)
{
    ExtraSource &e = recipe_.extras.add();
    for (char *f : flags)
        e.flags.add() = f;
    e.path = path;
    return *this;
}

Test &Test::native_strict()
{
    recipe_.strict = true;
    return *this;
}

Test &Test::native_hosted()
{
    recipe_.hosted = true;
    return *this;
}

Test &Test::native_companion(const char *path)
{
    recipe_.companions.add() = text_dup(path);
    return *this;
}

Test &Test::settings_from_source()
{
    recipe_.settings = true;
    return *this;
}

Test &Test::directory(const char *path)
{
    recipe_.cwd = path;
    return *this;
}

Test &Test::xfail(const char *item)
{
    recipe_.xfail = item;
    return *this;
}

Test &Test::timeout(int milliseconds)
{
    recipe_.timeout_milliseconds = milliseconds;
    return *this;
}

Test &Test::output_free()
{
    recipe_.output_free = true;
    return *this;
}

Test &Test::link_only()
{
    recipe_.build = 1;
    return *this;
}

Test &Test::compile_only()
{
    recipe_.build = 2;
    return *this;
}

Test &Test::tag(const char *word)
{
    case_tag_add(name_, word);
    return *this;
}

Test &Test::needs_process()
{
    recipe_.needs_process = true;
    return *this;
}

Test &Test::stdin_text(const char *text)
{
    recipe_.stdin_text = text;
    return *this;
}

Test &Test::arguments(std::initializer_list<const char *> argv)
{
    for (const char *a : argv)
        recipe_.arguments.add() = a;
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
    Test *t = static_cast<Test *>(calloc(1, sizeof(Test))); // (never freed)
    *t = Test(name);
    tests_.add() = t;
    return *t;
}

void Collector::expand(Array<Instance> *instances, Array<char *> *dropped)
{
    for (char *why : suite_drops_)
        dropped->add() = why;
    for (Test *t : tests_) {
        IdSet seen_ids;
        size_t product = 1; /* one id per product case, plus one per row */
        for (const Test::Axis &a : t->axes_)
            product *= static_cast<size_t>(a.values.n);
        size_t id_count = product + static_cast<size_t>(t->rows_.n);
        id_set_make(&seen_ids, id_count);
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
            const char *plain_why = nullptr;
            for (const Test::Exclusion &e : t->exclusions_)
                if (matches(inst.bindings, e.bindings))
                    plain_why = e.why;
            if (plain_why)
                dropped->add() = text_format("%s: %s", t->name_, plain_why);
            else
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
            id_claim(t->name_, &seen_ids, id);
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
            id_claim(t->name_, &seen_ids, inst.id);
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
    if (o.list && o.why &&
        !carried_skips) /* (a list of names has nothing to expand; pytest lists ids only: --why adds the shape) */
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
    /* a replay file picks the cases check_run dispatches, whatever -k says: the fixtures follow the same cases */
    Array<char *> replay_ids;
    if (o.replay) {
        size_t replay_length = 0;
        if (char *replay_text = file_text(o.replay, &replay_length))
            for (char *rest = replay_text, *line = nullptr;
                 (line = strsep(&rest, "\n"));) {
                size_t n = strlen(line);
                while (n && (line[n - 1] == '\r' || line[n - 1] == ' '))
                    line[--n] = 0;
                if (*line)
                    replay_ids.add() = line;
            }
    }
    auto *wanted = static_cast<bool *>(
        calloc(static_cast<size_t>(slots) + 1, sizeof(bool)));
    for (int k = 0; k < run.instances.n; k++) {
        bool *needed = nullptr;
        for (const Test *t : collector.tests_) {
            if (strcmp(t->name_, run.instances[k].test))
                continue;
            if (forked)
                cases.timeouts.add() = t->recipe_.timeout_milliseconds;
            if (!t->uses_.n)
                break;
            needed = static_cast<bool *>(
                calloc(static_cast<size_t>(slots) + 1, sizeof(bool)));
            for (int u : t->uses_)
                needed[u] = true;
            break;
        }
        if (needed) {
            FixtureRun scan(collector.fixtures_);
            scan.closure(needed);
            bool selected = case_selected(o, run.instances[k].id);
            if (o.replay) {
                selected = false;
                for (const char *id : replay_ids)
                    if (!strcmp(id, run.instances[k].id))
                        selected = true;
            }
            if (!o.list && selected)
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

namespace vtest_suite
{

/* "{axis}" in TEXT replaced by the instance's value of that axis (all occurrences) */
static char *axis_substitute(const char *text, const Instance &instance)
{
    /* one pass over the original: a value that contains "{axis}" is not scanned again */
    Array<char> out;
    for (const char *at = text; *at;) {
        const Binding *found = nullptr;
        size_t name_length = 0;
        if (*at == '{') {
            const char *close = strchr(at, '}');
            if (close) {
                name_length = static_cast<size_t>(close - at - 1);
                for (const Binding &b : instance.bindings)
                    if (strlen(b.axis) == name_length &&
                        !strncmp(b.axis, at + 1, name_length))
                        found = &b;
            }
        }
        if (found) {
            for (const char *v = found->value; *v; v++)
                out.add() = *v;
            at += name_length + 2;
        } else {
            out.add() = *at++;
        }
    }
    out.add() = 0;
    return text_dup(out.v);
}

int collector_cases(const char *suite, Collector &collector, const Host &host,
                    const Options &o, Collected *out)
{
    Array<Instance> instances;
    Array<char *> dropped;
    collector.expand(&instances, &dropped);
    for (char *why : dropped) {
        char *colon = strstr(why, ": ");
        if (colon) {
            *colon = 0;
            case_drop(out, why, colon + 2);
        } else
            case_drop(out, suite, why);
    }
    for (const Instance &instance : instances) {
        const Test *t = nullptr;
        for (const Test *candidate : collector.tests_)
            if (!strcmp(candidate->name_, instance.test))
                t = candidate;
        const Test::Recipe &r = t->recipe_;
        const char *source = r.source;
        if (source)
            source = axis_substitute(source, instance);
        if (!r.source)
            collection_error(
                instance.test,
                "has no source: a recipe test names its main source");
        Case *made = nullptr;
        if (r.has_raw) {
            made = &case_add(out, suite, instance.id, source, o);
            for (const Test::Recipe::RawCompile &k : r.raw_compiles)
                compile_add(made, k.argv.v, k.argv.n);
            if (r.runtime)
                runtime_source_add(host, made);
            if (r.cxx_runtime)
                cxx_runtime_add_to(host, made);
            if (r.symbols)
                made->symbols_path = text_dup(r.symbols);
            if (r.settings) {
                size_t length = 0;
                char *text = file_text(source, &length);
                if (!text)
                    collection_error(instance.test,
                                     text_format("cannot read %s", source));
                case_settings_read(made, text);
                free(text);
            }
        } else if (r.native) {
            Array<char *> flags;
            for (const char *f : r.native_flags)
                flags.add() = axis_substitute(f, instance);
            if (collector.skips_)
                made = table_case_add(host, o, out, *collector.skips_, suite,
                                      instance.id, source, flags, r.plain_ok);
            else
                made = &native_case_add(host, o, out, suite, instance.id,
                                        source, flags, r.hosted, r.plain_ok,
                                        &r.companions, !r.strict);
            if (!made)
                continue;
            for (const Test::ExtraSource &e : r.extras) {
                Array<char *> all;
                c_native_flags(host, o, &all, false);
                for (char *f : e.flags)
                    all.add() = f;
                for (int k = 0; k < o.vflags.n; k++)
                    all.add() = text_dup(o.vflags.v[k]);
                all.add() = text_dup(e.path);
                compile_add(made, all.v, all.n);
            }
            if (r.settings) {
                size_t length = 0;
                char *text = file_text(source, &length);
                if (!text)
                    collection_error(instance.test,
                                     text_format("cannot read %s", source));
                case_settings_read(made, text);
                free(text);
            }
            if (r.expectation) {
                if (file_exists(r.expectation))
                    expectation_read(r.expectation, &made->expect);
                made->expect_path = text_dup(r.expectation);
            }
        } else {
            /* probes that each name their own expectation need no native NAME.expect parsed */
            bool own_expectations = r.probes.n > 0;
            for (const Test::OwnedProbe &spec : r.probes)
                if (!spec.expectation)
                    own_expectations = false;
            made = &case_add(out, suite, instance.id, source, o, true,
                             !own_expectations);
            if (r.expectation)
                made->expect_path = text_dup(r.expectation);
        }
        Case &c = *made;
        for (const Test::OwnedProbe &spec : r.probes) {
            Array<char *> argv;
            for (const char *a : spec.argv)
                argv.add() = axis_substitute(a, instance);
            const char *expect = c.expect_path;
            if (spec.expectation)
                expect = axis_substitute(spec.expectation, instance);
            if (spec.expectation && !*spec.expectation)
                expect =
                    nullptr; /* "": a probe with no snapshot (it has checks or a verifier) */
            Probe &p = probe_add(&c, argv.v, argv.n, expect);
            if (spec.copy_directory)
                p.copy_directory =
                    axis_substitute(spec.copy_directory, instance);
            if (spec.render_argument)
                p.render_argument =
                    axis_substitute(spec.render_argument, instance);
            p.checks = spec.checks;
            p.skip_if_fails = spec.skip_if_fails;
            p.verify = spec.verify;
            if (spec.section)
                p.section = axis_substitute(spec.section, instance);
            p.link = spec.link;
            p.compare_as_elf = spec.compare_as_elf;
            p.verify_reads_streams = spec.verify_reads_streams;
            p.render = spec.render;
            if (spec.alternative.n) {
                char **alt = static_cast<char **>(
                    calloc(static_cast<size_t>(spec.alternative.n) + 1,
                           sizeof(char *)));
                for (int k = 0; k < spec.alternative.n; k++)
                    alt[k] = axis_substitute(spec.alternative[k], instance);
                p.alternative.argv = alt;
                p.alternative.argc = spec.alternative.n;
            }
            if (spec.error_contains)
                p.error_contains = text_dup(spec.error_contains);
            p.format = spec.format;
            if (spec.output_file)
                p.output_file = text_dup(spec.output_file);
            p.mask_x87_padding = spec.mask_x87_padding;
        }
        if (r.cwd)
            c.cwd = text_dup(r.cwd);
        if (r.xfail)
            c.xfail = text_dup(r.xfail);
        /* (only what the recipe sets: the source's own settings may have set these already) */
        if (r.timeout_milliseconds)
            c.timeout_milliseconds = r.timeout_milliseconds;
        if (r.output_free)
            c.output_free = true;
        if (r.needs_process)
            c.needs_process = true;
        if (r.build == 1)
            c.build = Case::Build::LinkOnly;
        if (r.build == 2)
            c.build = Case::Build::CompileOnly;
        if (r.stdin_text)
            c.stdin_text = text_dup(r.stdin_text);
        for (const char *a : r.arguments)
            c.args.add() = text_dup(a);
    }
    return 0;
}

} // namespace vtest_suite
