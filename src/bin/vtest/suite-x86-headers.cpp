/*
 * x86-headers: every intrinsic of the headers' table (src/headers/x86-intrinsics.txt), called on
 * pseudo-random and extreme operands as C and as C++, with vroom's own headers.
 *
 * A case is the intrinsics of one target feature: one program, which digests each intrinsic's results and the
 * memory it wrote, and names those whose digest is not the recorded one
 * (src/test/x86intrinsics/header-digests.txt: NAME DIGEST).  The digests were taken once from the same programs with
 * other compilers' headers: they stay in build/vtest-x86-headers, include no header by a path, and print
 * every digest when they get an argument.  A new row needs its line there.
 *
 * A NaN counts as one value: which operand's NaN an addition returns is the compiler's choice.  The
 * reciprocal approximations, which differ between processors, are digested as their error, rounded.
 */
#include "check.h"
#include "collector.h"
#include "common/buffer.h"
#include "host-cpu.h"
#include "native.h"
#include "x86-table.h"
#include <host/posix.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

const char *const prelude = R"VPROBE(#include <immintrin.h>
#include <stdio.h>
#include <string.h>

static unsigned long long digest, state;
static int show, wrong;
static unsigned char data[6][32] __attribute__((aligned(32)));
static unsigned char memory[4096] __attribute__((aligned(64)));

static void add(const void *p, int size)
{
    const unsigned char *b = (const unsigned char *)p;
    for (int i = 0; i < size; i++)
        digest = (digest ^ b[i]) * 0x100000001b3ull;
}
static void add_float(const void *p, int size)
{
    for (int i = 0; i < size; i += 4) {
        unsigned int v;
        memcpy(&v, (const char *)p + i, 4);
        if ((v & 0x7fffffff) > 0x7f800000)
            v = 0x7fc00000;
        add(&v, 4);
    }
}
static void add_double(const void *p, int size)
{
    for (int i = 0; i < size; i += 8) {
        unsigned long long v;
        memcpy(&v, (const char *)p + i, 8);
        if ((v & 0x7fffffffffffffffull) > 0x7ff0000000000000ull)
            v = 0x7ff8000000000000ull;
        add(&v, 8);
    }
}
/* the product of an approximation and what it approximates, to 1/256 */
static void add_near(const void *p, const void *of, int size, int squared)
{
    for (int i = 0; i < size; i += 4) {
        float r, x;
        memcpy(&r, (const char *)p + i, 4);
        memcpy(&x, (const char *)of + i, 4);
        long long v = (long long)((double)r * x * (squared ? r : 1.0f) * 256 + 0.5);
        add(&v, 8);
    }
}
static unsigned long long next(void)
{
    state = state * 6364136223846793005ull + 1442695040888963407ull;
    return state ^ (state >> 29);
}
static void fill(int round)
{
    /* (few enough that two operands are often equal, or both a NaN) */
    static const float special[10] = {
        0.0f, -0.0f, 1.0f, -1.5f, __builtin_inff(), -__builtin_inff(),
        __builtin_nanf(""), -__builtin_nanf(""), 1e-42f, 3e9f};
    for (int i = 0; i < 6 * 32 + 4096; i += 8) {
        unsigned long long r = next();
        if (round % 8 == 1)
            r &= 0x0303030303030303ull;
        if (round % 8 == 2)
            r = 0x8000800080008000ull;
        if (round % 8 == 3)
            r = 0x7fff7fff80008000ull;
        if (round % 8 == 4) {
            float f[2] = {(float)((int)r % 1000) / 8,
                          (float)((int)(r >> 32) % 1000) / 8};
            memcpy(&r, f, 8);
        }
        if (round % 8 == 5) {
            double d = (double)(int)r / 16;
            memcpy(&r, &d, 8);
        }
        if (round % 16 == 8) {
            float f[2] = {special[r % 10], special[(r >> 8) % 10]};
            memcpy(&r, f, 8);
        }
        if (round % 16 == 13) {
            double d = special[r % 10];
            memcpy(&r, &d, 8);
        }
        memcpy(i < 6 * 32 ? (unsigned char *)data + i : memory + i - 6 * 32, &r, 8);
    }
    if (round % 8 == 6)
        memcpy(data[1], data[0], 32);
    if (round % 8 == 7)
        for (int o = 1; o < 6; o++)
            for (int i = 0; i < 32; i += 8) {
                unsigned long long small = next() & 0x1f;
                memcpy(data[o] + i, &small, 8);
            }
}
static void plain(void)
{
    for (int i = 0; i < 6 * 32; i += 4) {
        float f = (float)(next() % 100000 + 1) / 16;
        memcpy((unsigned char *)data + i, &f, 4);
    }
}
static void one(const char *name, void (*run)(void), unsigned long long expected)
{
    digest = 0xcbf29ce484222325ull;
    state = 1;
    for (int round = 0; round < 48; round++) {
        fill(round);
        run();
    }
    if (show)
        printf("%s %016llx\n", name, digest);
    else if (digest != expected && wrong++ < 12)
        printf("%s ", name);
}

)VPROBE";

struct Case {
    int first = 0, count = 0;
    const char *target = nullptr;
    bool cxx = false;
};

struct Digest {
    char *name = nullptr;
    unsigned long long value = 0;
};

struct State {
    Host host = {};
    char *work = nullptr;
    const char *level = "-O2";
    X86Table table;
    common::vector<Case> cases;
    common::vector<Digest> digests;
};

State state;

bool holds(const char *text, const char *part)
{
    return strstr(text, part) != nullptr;
}

/* the constants a constant parameter is tried with */
void constants_of(const X86Parameter &parameter, common::vector<int> *out)
{
    if (parameter.scale) {
        for (int value = 1; value <= 8; value *= 2)
            out->push_back(value);
        return;
    }
    const int values = 1 << parameter.bits;
    if (parameter.bits <= 5) {
        for (int value = 0; value < values; value++)
            out->push_back(value);
        return;
    }
    for (int i = 0; i < 24; i++)
        out->push_back((i * 37 + 11) & (values - 1));
}

/* the statements that make the operands a0, a1, ... */
void operands_append(common::Buffer *out, const X86Intrinsic &intrinsic)
{
    int index = 0, pointers = 0;
    const bool anywhere = holds(intrinsic.name, "loadu") ||
                          holds(intrinsic.name, "storeu") ||
                          holds(intrinsic.name, "lddqu");
    for (const X86Parameter &p : intrinsic.parameters) {
        const int at = index++;
        if (p.constant())
            continue;
        if (strchr(p.type, '*')) {
            buffer_format_append(out, "    %sa%d = (%s)(memory + %d);\n",
                                 p.type, at, p.type,
                                 1024 + 64 * pointers++ + anywhere);
            continue;
        }
        if (!strncmp(p.type, "__m", 3)) {
            buffer_format_append(
                out, "    %s a%d; memcpy(&a%d, data[%d], sizeof a%d);\n",
                p.type, at, at, at % 6, at);
            if (!strcmp(p.name, "vindex")) /* (within `memory`) */
                buffer_format_append(
                    out,
                    "    { %s; memcpy(v, &a%d, sizeof v); for (unsigned i "
                    "= 0; i < sizeof v / sizeof v[0]; i++) v[i] &= 31; "
                    "memcpy(&a%d, v, sizeof v); }\n",
                    text_format(holds(intrinsic.name, "i32gather")
                                    ? "int v[sizeof a%d / 4]"
                                    : "long long v[sizeof a%d / 8]",
                                at),
                    at, at);
            continue;
        }
        if (!strcmp(intrinsic.name, "_xgetbv")) {
            buffer_format_append(out, "    %s a%d = 0;\n", p.type, at);
            continue;
        }
        if (!strcmp(p.type, "float") || !strcmp(p.type, "double"))
            buffer_format_append(
                out, "    %s a%d; memcpy(&a%d, data[%d] + %d, sizeof a%d);\n",
                p.type, at, at, at % 6, at / 6 * 8 % 32, at);
        else /* (a count or a length: small ones too) */
            buffer_format_append(
                out,
                "    %s a%d = (%s)(next() >> 7); if (a%d & 1) a%d &= 0x1f;\n",
                p.type, at, p.type, at, at);
    }
}

void call_append(common::Buffer *out, const X86Intrinsic &intrinsic,
                 const int *constant)
{
    const bool value = strcmp(intrinsic.result, "void") != 0;
    const bool compared = !intrinsic.note || strcmp(intrinsic.note, "low") == 0;
    buffer_format_append(out, "    { ");
    if (value && compared)
        buffer_format_append(out, "%s r = ", intrinsic.result);
    else if (value)
        buffer_format_append(out, "(void)");
    buffer_format_append(out, "%s(", intrinsic.name);
    int index = 0;
    for (const X86Parameter &p : intrinsic.parameters) {
        if (index)
            buffer_format_append(out, ", ");
        if (p.constant())
            buffer_format_append(out, "%d", *constant);
        else
            buffer_format_append(out, "a%d", index);
        index++;
    }
    buffer_format_append(out, "); ");
    if (value && compared) {
        const char *size = "sizeof r";
        if (intrinsic.note)
            size = "sizeof r / 2";
        if (holds(intrinsic.name, "_rcp_") || holds(intrinsic.name, "_rsqrt_"))
            buffer_format_append(out, "add_near(&r, &a0, %s, %d);", size,
                                 holds(intrinsic.name, "_rsqrt_"));
        else if (!strcmp(intrinsic.result, "float") ||
                 !strcmp(intrinsic.result, "__m128") ||
                 !strcmp(intrinsic.result, "__m256"))
            buffer_format_append(out, "add_float(&r, %s);", size);
        else if (!strcmp(intrinsic.result, "double") ||
                 !strcmp(intrinsic.result, "__m128d") ||
                 !strcmp(intrinsic.result, "__m256d"))
            buffer_format_append(out, "add_double(&r, %s);", size);
        else
            buffer_format_append(out, "add(&r, %s);", size);
    }
    buffer_format_append(out, " }\n");
}

void intrinsic_append(common::Buffer *out, const X86Intrinsic &intrinsic)
{
    buffer_format_append(out, "static void t%s(void)\n{\n", intrinsic.name);
    if (holds(intrinsic.name, "_rcp_") || holds(intrinsic.name, "_rsqrt_"))
        buffer_format_append(out, "    plain();\n");
    operands_append(out, intrinsic);
    bool writes = false;
    for (const X86Parameter &p : intrinsic.parameters)
        writes |= strchr(p.type, '*') && !holds(p.type, "const ");
    if (intrinsic.macro()) {
        common::vector<int> constants;
        constants_of(intrinsic.parameters[intrinsic.parameters.size() - 1],
                     &constants);
        for (const int constant : constants)
            call_append(out, intrinsic, &constant);
    } else {
        call_append(out, intrinsic, nullptr);
    }
    if (writes && !intrinsic.note)
        buffer_format_append(out, "    add(memory + 1024, 256);\n");
    buffer_format_append(out, "}\n");
}

char *program_text(const Case &one)
{
    common::Buffer out = {};
    buffer_string_append(&out, prelude);
    for (int i = 0; i < one.count; i++)
        intrinsic_append(&out, state.table.intrinsics[one.first + i]);
    buffer_format_append(&out, "\nint main(int argc, char **argv)\n{\n    "
                               "(void)argv;\n    show = argc > 1;\n");
    for (int i = 0; i < one.count; i++) {
        const X86Intrinsic &intrinsic = state.table.intrinsics[one.first + i];
        if (intrinsic.note && strcmp(intrinsic.note, "low") != 0) {
            const char *when = "";
            if (!strcmp(intrinsic.note, "state"))
                when = "if (argc > 99) ";
            buffer_format_append(&out, "    %st%s();\n", when, intrinsic.name);
            continue;
        }
        unsigned long long expected = 0;
        for (const Digest &digest : state.digests)
            if (!strcmp(digest.name, intrinsic.name))
                expected = digest.value;
        buffer_format_append(&out, "    one(\"%s\", t%s, 0x%016llxull);\n",
                             intrinsic.name, intrinsic.name, expected);
    }
    buffer_format_append(&out, "    return wrong != 0;\n}\n");
    return text_format("%.*s", static_cast<int>(out.n), out.p);
}

char *judge(void *, const Instance &instance)
{
    const Case &one = state.cases[instance.index];
    char *tag = text_format("%s%s", one.target, one.cxx ? "-cxx" : "");
    char *source = text_format("%s/%s.c", state.work, tag);
    FILE *f = fopen(source, "wb");
    if (!f)
        return text_format("cannot write %s", source);
    fputs(program_text(one), f);
    fclose(f);
    char *object = text_format("%s/%s.o", state.work, tag);
    common::vector<char *> a;
    a.push_back(text_dup("-x"));
    a.push_back(text_dup(one.cxx ? "c++" : "c"));
    a.push_back(text_dup("-nostdinc"));
    for (const char *directory : {"freestanding", "x86", ""}) {
        a.push_back(text_dup("-isystem"));
        a.push_back(text_format("%s/%s", state.host.headers, directory));
    }
    for (const char *directory :
         {"/usr/include/x86_64-linux-gnu", "/usr/include"}) {
        a.push_back(text_dup("-isystem"));
        a.push_back(text_dup(directory));
    }
    if (strcmp(one.target, "-") != 0)
        a.push_back(text_format("-m%s", one.target));
    a.push_back(text_dup(state.level));
    a.push_back(text_dup("-c"));
    a.push_back(source);
    a.push_back(text_dup("-o"));
    a.push_back(object);
    char *err = nullptr;
    if (compile_capture(state.host.source_root, a.data(),
                        static_cast<int>(a.size()), &err, nullptr))
        return text_format("%.1500s", text_or_empty(err));
    if (strcmp(one.target, "-") != 0 && host_cpu_first_missing(one.target))
        return nullptr; /* compiled only */
    NativeResult r = native_link_and_run(state.host, state.work, tag, &object,
                                         1, nullptr, 0, false);
    if (r.why)
        return r.why;
    if (r.signal || r.timed_out)
        return text_format("signal %d%s", r.signal,
                           r.timed_out ? ", timed out" : "");
    if (r.exit_code)
        return text_format("other results: %s", text_or_empty(r.output));
    return nullptr;
}

int run_x86_headers(const Host &h, const Options &o)
{
    if (!host_has_runtime(h) || strcmp(h.cpu, "x86_64") != 0) {
        fprintf(stderr, "x86-headers: needs x86-64 Linux with glibc\n");
        return 0;
    }
    host_cpu_override(o.cpu_mask, o.cpu_claim);
    state.host = h;
    state.level = o.level;
    char *text = file_text(
        text_format("%s/src/headers/x86-intrinsics.txt", h.source_root),
        nullptr);
    char *digests =
        file_text(text_format("%s/src/test/x86intrinsics/header-digests.txt",
                              h.source_root),
                  nullptr);
    if (!text || !digests) {
        fprintf(stderr, "x86-headers: no table or no digests\n");
        return 2;
    }
    if (const char *why = x86_table_read(text, &state.table)) {
        fprintf(stderr, "x86-headers: x86-intrinsics.txt: %s\n", why);
        return 2;
    }
    for (char *line = nullptr; (line = strsep(&digests, "\n"));) {
        if (!*line || *line == '#')
            continue;
        Digest &digest = state.digests.emplace_back();
        digest.name = strsep(&line, " ");
        digest.value = strtoull(text_or_empty(line), nullptr, 16);
    }
    mkdir(text_format("%s/build", h.source_root), 0777);
    state.work =
        text_format("%s/build/vtest-x86-headers%s", h.source_root, o.level);
    mkdir(state.work, 0777);
    Collector collector;
    for (const bool cxx : {false, true})
        for (const X86Header &header : state.table.headers)
            for (const X86Section &section : header.sections) {
                if (!section.target)
                    continue;
                Case &one = state.cases.emplace_back();
                one.first = section.first;
                one.count = section.count;
                one.target = section.target;
                one.cxx = cxx;
                collector.test(text_format("%s %s (%d intrinsics)",
                                           cxx ? "c++" : "c", section.target,
                                           section.count));
            }
    return collector_run("x86-headers", collector, judge, nullptr, o, true);
}

Suite x86_headers_suite = {
    .name = "x86-headers",
    .covers = "src/headers/x86-intrinsics.txt src/headers/x86",
    .about = "every x86 intrinsic of vroom's headers, on pseudo-random "
             "operands, against recorded results",
    .run = run_x86_headers};
SuiteRegistration x86_headers_registration(&x86_headers_suite);

} // namespace

} // namespace vtest_suite
