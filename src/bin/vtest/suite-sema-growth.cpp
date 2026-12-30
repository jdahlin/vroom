/*
 * The sema-growth suite: what the analysis of a program shape costs at a size and at four
 * times that size, and what the code generation of a function with many cleanups does.  A walk that asks each path instead of each class, or compares each declaration
 * with all the others, passes every other suite and never ends on a large program.  Each shape is
 * written here, compiled with -fsyntax-only (or, for what only the symbols or the code ask, to an
 * object, and for the variables' locations at -O2 -g) in this thread, and its cost read from the thread's
 * counter: instructions, else cycles, else processor time.  `most` is the largest quotient
 * of the two costs: 8 for a shape that is to be linear (4), 32 for one that is quadratic (16; clang
 * is too), where a cubic one is 64 and one that doubles with each level 2^15 and more.
 */
#include "check.h"
#include "collector.h"
#include "port/performance-counters.h"
#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

struct Shape {
    const char *name = nullptr;
    int size = 0;
    int most = 0;
    void (*write)(FILE *f, int n) = nullptr;
    /* compiled to an object: its cost is of the symbols, or of the code at `level` */
    bool emitted = false;
    const char *level = "-O0";
    const char *target = "--target=x86_64-linux-gnu";
    /* with -g: its cost is of the variables' locations too */
    bool debug = false;
};

/* each of the N classes has two members of the one before */
void nested_members(FILE *f, int n, const char *first)
{
    fprintf(f, "struct T0 { %s };\n", first);
    for (int i = 1; i <= n; i++)
        fprintf(f, "struct T%d { T%d a, b; };\n", i, i - 1);
}

/* N virtual diamonds, each on the one before */
void diamonds(FILE *f, int n, const char *first)
{
    fprintf(f, "struct A0 { %s };\n", first);
    for (int i = 1; i <= n; i++)
        fprintf(f,
                "struct L%d : virtual A%d {}; struct R%d : virtual A%d {};\n"
                "struct A%d : L%d, R%d {};\n",
                i, i - 1, i, i - 1, i, i, i);
}

/* ([over.best.ics]/4: no constructor takes more than two) */
void nested_braces(FILE *f, int n)
{
    fputs("struct A { A(int); A(const A &); };\n"
          "template <class T> concept Listed = requires { T",
          f);
    for (int i = 0; i < n; i++)
        fputs("{", f);
    fputs("1", f);
    for (int i = 0; i < n; i++)
        fputs("}", f);
    fputs("; };\nstatic_assert(!Listed<A>);\n", f);
}

void throwing_construction(FILE *f, int n)
{
    nested_members(f, n, "T0(); int x;");
    fprintf(f, "static_assert(!noexcept(T%d()));\n", n);
}

void throwing_destruction(FILE *f, int n)
{
    nested_members(f, n, "~T0() noexcept(false); int x;");
    fprintf(f, "void g(T%d *p) { static_assert(!noexcept(p->~T%d())); }\n", n,
            n);
}

void structural_type(FILE *f, int n)
{
    nested_members(f, n, "int x;");
    fprintf(f, "template <T%d V> struct Q;\n", n);
}

void default_construction(FILE *f, int n)
{
    nested_members(f, n, "int x;");
    fprintf(f, "static_assert(__is_constructible(T%d));\n", n);
}

void virtual_bases(FILE *f, int n)
{
    diamonds(f, n, "int x;");
    fprintf(f, "A%d a;\n", n);
}

void virtual_overriders(FILE *f, int n)
{
    diamonds(f, n,
             "int data; void member(); virtual ~A0(); virtual void f() = 0;");
    fprintf(f,
            "struct Z : A%d { Z(); ~Z(); void f() override; };\n"
            "void h(A0 &);\n"
            "int g(Z &z, Z *p, const Z &k)\n"
            "{\n"
            "    z.member(); h(z); Z y(k); y = k; delete new Z;\n"
            "    return z.data + (static_cast<A0 *>(p) != nullptr);\n"
            "}\n",
            n);
}

void using_declarations(FILE *f, int n)
{
    fputs("namespace m {\n", f);
    for (int i = 0; i < n; i++)
        fprintf(f, "struct T%d {}; void f(T%d);\n", i, i);
    fputs("}\nnamespace k { using m::f; }\nusing k::f;\nvoid g()\n{\n", f);
    for (int i = 0; i < n; i++)
        fprintf(f, "    f(m::T%d());\n", i);
    fputs("}\n", f);
}

void using_directives(FILE *f, int n)
{
    for (int i = 0; i < n; i++)
        fprintf(f, "namespace n%d { int x%d; } using namespace n%d;\n", i, i,
                i);
    fputs("void g()\n{\n", f);
    for (int i = 0; i < n; i++)
        fprintf(f, "    x%d = 1;\n", i);
    fputs("}\n", f);
}

void friends_of_one_name(FILE *f, int n)
{
    fputs("struct X {};\n", f);
    for (int i = 0; i < n; i++)
        fprintf(f, "struct A%d { friend void f(X); friend void f(A%d); };\n", i,
                i);
    fputs("template <class... T> struct P {};\nvoid f(...);\nvoid g(P<A0", f);
    for (int i = 1; i < n; i++)
        fprintf(f, ", A%d", i);
    fputs("> p)\n{\n", f);
    for (int i = 0; i < n; i++)
        fputs("    f(p);\n", f);
    fputs("}\n", f);
}

void recursive_templates(FILE *f, int n)
{
    fprintf(f,
            "template <class...> struct L {};\n"
            "template <int N, class... T> struct F : F<N - 1, T..., int> {};\n"
            "template <class... T> struct F<0, T...> { using t = L<T...>; };\n"
            "F<%d>::t x;\n",
            n);
}

void virtual_functions(FILE *f, int n)
{
    fputs("struct B {\n", f);
    for (int i = 0; i < n; i++)
        fprintf(f, "    virtual void f%d();\n", i);
    fputs("};\nstruct D : B {\n", f);
    for (int i = 0; i < n; i++)
        fprintf(f, "    void f%d() override;\n", i);
    fputs("};\nD d;\n", f);
}

/* N constructors and N default member initializers in a program with a source location builtin; the
   parameters have few characters for each */
void constructors_and_initializers(FILE *f, int n)
{
    fputs("inline const char *here(const char *f = __builtin_FUNCTION()) { "
          "return f; }\n"
          "template <int> struct P;\nstruct A {\n    const char *place = "
          "here();\n",
          f);
    for (int i = 0; i < n; i++)
        fprintf(f, "    int m%d = %d + 1;\n    A(P<%d> *) {}\n", i, i, i);
    fputs("};\n", f);
}

/* inline members call a name that only argument-dependent lookup finds, after N other declarations */
void hidden_friends(FILE *f, int n)
{
    fputs("struct A { friend int hidden(A); };\n", f);
    for (int i = 0; i < n; i++)
        fprintf(f,
                "struct S%d { int f(A a) { return hidden(a); } int g(A a) { "
                "return hidden(a); } };\n",
                i);
}

void refused_access(FILE *f, int n)
{
    fputs("struct B0 { protected: int x; private: int y; };\n", f);
    for (int i = 1; i <= n; i++)
        fprintf(f,
                "struct L%d : virtual B%d {}; struct R%d : virtual B%d {};\n"
                "struct B%d : L%d, R%d {};\n"
                "struct M%d : protected virtual B%d {};\n",
                i, i - 1, i, i - 1, i, i, i, i, i - 1);
    fprintf(
        f,
        "template <class T> concept Names = requires(T t) { t.x; };\n"
        "template <class T> concept NamesPrivate = requires(T t) { t.y; };\n"
        "static_assert(!Names<B%d> && !NamesPrivate<B%d>);\n"
        "static_assert(!__is_convertible(M%d *, B0 *));\n",
        n, n, n);
}

void deleted_copies(FILE *f, int n)
{
    nested_members(f, n,
                   "T0(); T0(const T0 &) = delete; "
                   "T0 &operator=(const T0 &) = delete; int x;");
    fprintf(f,
            "static_assert(!__is_constructible(T%d, const T%d &));\n"
            "static_assert(!__is_assignable(T%d &, const T%d &));\n",
            n, n, n, n);
}

void deleted_destructors(FILE *f, int n)
{
    nested_members(f, n, "~T0() = delete; int x;");
    diamonds(f, n, "private: ~A0(); int x;");
    fprintf(f,
            "static_assert(!__is_destructible(T%d));\n"
            "static_assert(!__is_destructible(A%d));\n",
            n, n);
}

/* a conversion function, public and private, and an enumerator that is not
   accessible, found through N diamonds */
void inherited_names(FILE *f, int n)
{
    diamonds(f, n,
             "operator int() const; protected: enum { e }; "
             "private: operator int *() const;");
    fprintf(f,
            "int g(A%d &a) { return a; }\n"
            "static_assert(!__is_convertible(A%d, int *));\n"
            "template <class T> concept Names = requires { T::e; };\n"
            "static_assert(!Names<A%d>);\n",
            n, n, n);
}

void const_objects(FILE *f, int n)
{
    diamonds(f, n, "int x = 1;");
    fprintf(f, "const A%d a;\n", n);
}

/* the traits that ask the class of each subobject */
void subobject_traits(FILE *f, int n)
{
    nested_members(f, n, "int x;");
    fputs("struct U0 { int x; };\n"
          "struct E0 { int x; bool operator==(const E0 &) const = default; "
          "};\n",
          f);
    for (int i = 1; i <= n; i++)
        fprintf(f,
                "struct U%d { U%d a, b; };\n"
                "struct E%d { E%d a, b; "
                "bool operator==(const E%d &) const = default; };\n",
                i, i - 1, i, i - 1, i);
    fprintf(f,
            "static_assert(__has_unique_object_representations(T%d));\n"
            "static_assert(__is_trivially_relocatable(T%d));\n"
            "static_assert(__is_layout_compatible(T%d, U%d));\n"
            "static_assert(__is_trivially_equality_comparable(E%d));\n",
            n, n, n, n, n);
}

/* two classes at each level, each made of both below: the members of one are
   compared with either in turn, and a union's in any order */
void layout_pairs(FILE *f, int n)
{
    fputs("struct U0 { int x; };\nstruct V0 { int x; };\n"
          "struct T0 { int x; };\n"
          "union A0 { int x; };\nunion B0 { int x; };\n",
          f);
    for (int i = 1; i <= n; i++)
        fprintf(f,
                "struct U%d { U%d a; V%d b; };\n"
                "struct V%d { U%d a; V%d b; };\n"
                "struct T%d { T%d a, b; };\n"
                "union A%d { A%d a, b; int c; };\n"
                "union B%d { B%d a, b; float c; };\n",
                i, i - 1, i - 1, i, i - 1, i - 1, i, i - 1, i, i - 1, i, i - 1);
    fprintf(f,
            "static_assert(__is_layout_compatible(T%d, U%d));\n"
            "static_assert(!__is_layout_compatible(A%d, B%d));\n",
            n, n, n, n);
}

/* a symbol numbers its closure type among the unit's */
void closures(FILE *f, int n)
{
    fputs("template <class F> int call(F f) { return f(); }\n", f);
    for (int i = 0; i < n; i++)
        fprintf(f, "int g%d() { return call([] { return %d; }); }\n", i, i);
}

/* ... and a local class among its function's */
void local_classes(FILE *f, int n)
{
    fputs("template <class T> int value(T t) { return t.v; }\n", f);
    for (int i = 0; i < n; i++)
        fprintf(f,
                "int g%d() { struct L { int v = 1; }; return value(L{}); }\n",
                i);
}

/* each specialization looks for an earlier operator== of its parameters */
void befriending_specializations(FILE *f, int n)
{
    fputs("template <int> struct T { friend bool operator==(const T &, "
          "const T &) { return true; } };\n",
          f);
    for (int i = 0; i < n; i++)
        fprintf(f, "T<%d> v%d;\n", i, i);
}

/* a list is ranked and then converted, with the lists in it */
void nested_initializer_lists(FILE *f, int n)
{
    fputs("namespace std { using size_t = decltype(sizeof 0);\n"
          "template <class E> class initializer_list { const E *first; "
          "size_t count; }; }\n"
          "template <class T> struct V { V(); V(const V &); V(V &&); "
          "V(std::initializer_list<T>); };\n",
          f);
    for (int i = 0; i < n; i++)
        fputs("V<", f);
    fputs("int", f);
    for (int i = 0; i < n; i++)
        fputs(">", f);
    fputs(" v = ", f);
    for (int i = 1; i < n; i++)
        fputs("{{}, ", f);
    fputs("{1, 2}", f);
    for (int i = 1; i < n; i++)
        fputs("}", f);
    fputs(";\n", f);
}

/* each parameter's name is unlike those before it */
void parameters(FILE *f, int n)
{
    fputs("int f(int a", f);
    for (int i = 0; i < n; i++)
        fprintf(f, ", int a%d", i);
    fprintf(f, ") { return a%d; }\n", n - 1);
}

/* each object's constructor has an unwind path of its own, into a chain of cleanups as long as the
   objects before it */
void local_cleanups(FILE *f, int n)
{
    fputs("struct D { D(); ~D(); };\nvoid h();\nvoid f()\n{\n", f);
    for (int i = 0; i < n; i++)
        fprintf(f, "    D d%d; h();\n", i);
    fputs("}\n", f);
}

/* ... and the pointer to each member is live until the last constructor returns */
void member_cleanups(FILE *f, int n)
{
    fputs("struct M { M(); M(const M &); ~M(); };\nstruct S {\n", f);
    for (int i = 0; i < n; i++)
        fprintf(f, "    M m%d;\n", i);
    fputs("};\nvoid f() { S s; S t = s; }\n", f);
}

/* N variables of one function, all live at once and most of them spilled */
void live_variables(FILE *f, int n)
{
    fputs("int g(int);\nint f(int a)\n{\n", f);
    for (int i = 0; i < n; i++)
        fprintf(f, "    int v%d = g(a + %d);\n", i, i);
    fputs("    int s = 0;\n", f);
    for (int i = 0; i < n; i++)
        fprintf(f, "    s = s * 3 + v%d;\n", i);
    fputs("    return s;\n}\n", f);
}

/* templates of one long expression each, instantiated: `first`, then `next`
   n times.  What is asked of a whole expression is asked at each level */
void instantiated(FILE *f, int n, const char *first, const char *next)
{
    fputs("struct B { int v; B &self(); };\n", f);
    for (int i = 0; i < 20; i++) {
        fprintf(f, "template <class T> void f%d(T, int a, B b) { (void)(%s", i,
                first);
        for (int k = 0; k < n; k++)
            fputs(next, f);
        fprintf(f, "); }\ntemplate void f%d<int>(int, int, B);\n", i);
    }
}

void instantiated_operators(FILE *f, int n)
{
    instantiated(f, n, "a", " + a");
}

void instantiated_calls(FILE *f, int n)
{
    instantiated(f, n, "b", ".self()");
}

constexpr std::array<Shape, 35> shapes = {{
    {.name = "nested-braces", .size = 5, .most = 8, .write = nested_braces},
    {.name = "throwing-construction",
     .size = 5,
     .most = 8,
     .write = throwing_construction},
    {.name = "throwing-destruction",
     .size = 5,
     .most = 8,
     .write = throwing_destruction},
    {.name = "structural-type", .size = 5, .most = 8, .write = structural_type},
    {.name = "default-construction",
     .size = 5,
     .most = 8,
     .write = default_construction},
    {.name = "virtual-bases", .size = 5, .most = 32, .write = virtual_bases},
    {.name = "virtual-overriders",
     .size = 5,
     .most = 32,
     .write = virtual_overriders},
    {.name = "virtual-overriders-msvc",
     .size = 5,
     .most = 32,
     .write = virtual_overriders,
     .target = "--target=x86_64-pc-windows-msvc"},
    {.name = "using-declarations",
     .size = 150,
     .most = 32,
     .write = using_declarations},
    {.name = "using-directives",
     .size = 150,
     .most = 32,
     .write = using_directives},
    {.name = "friends-of-one-name",
     .size = 75,
     .most = 32,
     .write = friends_of_one_name},
    {.name = "recursive-templates",
     .size = 75,
     .most = 32,
     .write = recursive_templates},
    {.name = "virtual-functions",
     .size = 500,
     .most = 8,
     .write = virtual_functions},
    {.name = "constructors-and-initializers",
     .size = 60,
     .most = 32,
     .write = constructors_and_initializers},
    {.name = "hidden-friends", .size = 800, .most = 8, .write = hidden_friends},
    {.name = "refused-access", .size = 6, .most = 32, .write = refused_access},
    {.name = "deleted-copies", .size = 3, .most = 8, .write = deleted_copies},
    {.name = "deleted-destructors",
     .size = 5,
     .most = 8,
     .write = deleted_destructors},
    {.name = "inherited-names",
     .size = 5,
     .most = 32,
     .write = inherited_names},
    {.name = "const-objects", .size = 5, .most = 32, .write = const_objects},
    {.name = "subobject-traits",
     .size = 5,
     .most = 8,
     .write = subobject_traits},
    {.name = "layout-pairs", .size = 5, .most = 8, .write = layout_pairs},
    {.name = "closures",
     .size = 500,
     .most = 8,
     .write = closures,
     .emitted = true},
    {.name = "local-classes",
     .size = 4000,
     .most = 8,
     .write = local_classes,
     .emitted = true},
    {.name = "befriending-specializations",
     .size = 1000,
     .most = 8,
     .write = befriending_specializations},
    {.name = "nested-initializer-lists",
     .size = 4,
     .most = 32,
     .write = nested_initializer_lists},
    {.name = "parameters", .size = 8000, .most = 8, .write = parameters},
    {.name = "local-cleanups",
     .size = 200,
     .most = 8,
     .write = local_cleanups,
     .emitted = true},
    {.name = "local-cleanups-optimized",
     .size = 200,
     .most = 8,
     .write = local_cleanups,
     .emitted = true,
     .level = "-O2"},
    {.name = "member-cleanups",
     .size = 250,
     .most = 8,
     .write = member_cleanups,
     .emitted = true},
    {.name = "member-cleanups-optimized",
     .size = 250,
     .most = 8,
     .write = member_cleanups,
     .emitted = true,
     .level = "-O2"},
    {.name = "member-cleanups-optimized-arm64",
     .size = 250,
     .most = 8,
     .write = member_cleanups,
     .emitted = true,
     .level = "-O2",
     .target = "--target=aarch64-linux-gnu"},
    {.name = "live-variables",
     .size = 1500,
     .most = 8,
     .write = live_variables,
     .emitted = true,
     .level = "-O2",
     .debug = true},
    {.name = "instantiated-operators",
     .size = 60,
     .most = 8,
     .write = instantiated_operators},
    {.name = "instantiated-calls",
     .size = 60,
     .most = 8,
     .write = instantiated_calls},
}};

/* what this thread has spent: its counters, and its processor time in
   nanoseconds (0 where the host has no such clock) */
struct Spent {
    port::Perf counters{};
    uint64_t time = 0;
};

Spent spent()
{
    Spent now{.counters = port::performance_now()};
#ifndef _WIN32
    timespec t{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    now.time = static_cast<uint64_t>(t.tv_sec) * 1000000000u +
               static_cast<uint64_t>(t.tv_nsec);
#endif
    return now;
}

/* the count a cost is read from: instructions, else cycles (0: neither) */
uint64_t count_of(const port::Perf &counters)
{
    if (counters.ins)
        return counters.ins;
    return counters.cyc;
}

struct Cost {
    char *why = nullptr;
    /* the least count of the compiles the counters counted all of
       (UINT64_MAX: of none), and the least processor time of all */
    uint64_t count = UINT64_MAX;
    uint64_t time = UINT64_MAX;
};

/* the least of three compiles of the shape at size N */
Cost cost_of(const Shape &shape, int n, const char *directory)
{
    char *file = text_format("%s.%d.cpp", shape.name, n);
    char *path = text_format("%s/%s", directory, file);
    FILE *f = fopen(path, "wb");
    if (!f)
        return {.why = text_format("cannot write %s", path)};
    shape.write(f, n);
    fclose(f);
    const char *output = "-fsyntax-only";
    if (shape.emitted)
        output = "-c";
    std::array<char *, 8> argv = {text_dup("-std=c++20"),
                                  text_dup(output),
                                  text_dup("-ftemplate-depth=1000"),
                                  text_dup("-w"),
                                  text_dup(shape.level),
                                  text_dup(shape.target),
                                  file,
                                  text_dup("-g")};
    /* (the last option is the debug shapes') */
    int argc = static_cast<int>(argv.size());
    if (!shape.debug)
        argc--;
    Cost cost;
    for (int i = 0; i < 3; i++) {
        char *err = nullptr;
        Spent before = spent();
        int status = compile_capture(directory, argv.data(), argc, &err);
        Spent after = spent();
        if (status)
            return {.why = text_format("%s: exited %d: %.600s", path, status,
                                       text_or_empty(err))};
        free(err);
        cost.time = std::min(cost.time, after.time - before.time);
        /* a counter the kernel gave to another user meanwhile read less
           than the compile ran, or nothing: that is no measurement */
        if (count_of(after.counters) &&
            port::performance_counted(before.counters, after.counters))
            cost.count = std::min(cost.count, count_of(after.counters) -
                                                  count_of(before.counters));
    }
    return cost;
}

char *judge(void *context, const Instance &instance)
{
    const auto *directory = static_cast<const char *>(context);
    for (const Shape &shape : shapes) {
        if (strcmp(shape.name, instance.test) != 0)
            continue;
        Cost small = cost_of(shape, shape.size, directory);
        if (small.why)
            return small.why;
        Cost large = cost_of(shape, shape.size * 4, directory);
        if (large.why)
            return large.why;
        /* both sizes in one unit: the counters' where each has a compile
           they counted, else processor time */
        const char *unit = "ns";
        uint64_t less = small.time, more = large.time;
        if (small.count != UINT64_MAX && large.count != UINT64_MAX) {
            unit = "counted";
            less = small.count;
            more = large.count;
        }
        if (more <= less * static_cast<uint64_t>(shape.most))
            return nullptr;
        return text_format(
            "size %d cost %llu, size %d cost %llu (%s): more than %d "
            "times as much",
            shape.size, static_cast<unsigned long long>(less), shape.size * 4,
            static_cast<unsigned long long>(more), unit, shape.most);
    }
    return text_dup("no such shape");
}

int run_suite(const Host &, const Options &o)
{
    char *directory = text_format("%s/sema-growth", o.out_directory);
    mkdir(o.out_directory, 0777);
    mkdir(directory, 0777);
    Collector collector;
    for (const Shape &shape : shapes)
        collector.test(shape.name);
    return collector_run("sema-growth", collector, judge, directory, o);
}

Suite growth_suite = {.name = "sema-growth",
                      .covers = "src/frontend/cplusplus/sema",
                      .about = "what sema costs as a program shape grows: no "
                               "worse than linear or quadratic",
                      .run = run_suite};
SuiteRegistration growth_registration(&growth_suite);

} // namespace

} // namespace vtest_suite
