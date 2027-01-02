/*
 * x86-headers and arm-headers: every intrinsic of a table (src/headers/x86-intrinsics.txt,
 * arm-intrinsics.txt), called on pseudo-random and extreme operands as C and as C++, with vroom's own headers.
 *
 * A case is up to 256 intrinsics of one target feature: one program, which digests each intrinsic's results and
 * the memory it wrote, and names those whose digest is not the recorded one
 * (src/test/x86intrinsics/header-digests.txt, src/test/a64intrinsics/header-digests.txt: NAME DIGEST).  The
 * digests were taken once from the same programs with other compilers' headers: they stay in
 * build/vtest-x86-headers and build/vtest-arm-headers, include no header by a path, and print every digest when
 * they get an argument.  A new row needs its line there.
 *
 * A NaN counts as one value: which operand's NaN an addition returns is the compiler's choice.  The
 * reciprocal approximations, which differ between processors, are digested as their error, rounded.
 */
#include "check.h"
#include "collector.h"
#include "common/buffer.h"
#include "host-cpu.h"
#include "native.h"
#include "intrinsic-table.h"
#include <algorithm>
#include <array>
#include <host/posix.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

const char *const x86_includes = R"VPROBE(#include <immintrin.h>
#include <stdio.h>
#include <string.h>
#define SLOT 32

)VPROBE";
const char *const arm_includes = R"VPROBE(#include <arm_acle.h>
#include <arm_neon.h>
#include <stdio.h>
#include <string.h>
#define SLOT 64

)VPROBE";
const char *const prelude = R"VPROBE(static unsigned long long digest, state;
static int show, wrong;
static unsigned char data[6][SLOT] __attribute__((aligned(SLOT)));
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
/* (`infinity`: of a half or a bfloat) */
static void add_half(const void *p, int size, unsigned int infinity)
{
    for (int i = 0; i < size; i += 2) {
        unsigned short v;
        memcpy(&v, (const char *)p + i, 2);
        if ((v & 0x7fffu) > infinity)
            v = 0x7fff;
        add(&v, 2);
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
    for (int i = 0; i < 6 * SLOT + 4096; i += 8) {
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
        memcpy(i < 6 * SLOT ? (unsigned char *)data + i : memory + i - 6 * SLOT, &r, 8);
    }
    if (round % 8 == 6)
        memcpy(data[1], data[0], SLOT);
    if (round % 8 == 7)
        for (int o = 1; o < 6; o++)
            for (int i = 0; i < SLOT; i += 8) {
                unsigned long long small = next() & 0x1f;
                memcpy(data[o] + i, &small, 8);
            }
}
static void plain(void)
{
    for (int i = 0; i < 6 * SLOT; i += 4) {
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
    bool half = false; /* those that need half-precision arithmetic */
};

/* the intrinsics of one program */
constexpr int case_limit = 256;

struct Digest {
    char *name = nullptr;
    unsigned long long value = 0;
};

struct State {
    Host host = {};
    char *work = nullptr;
    const char *level = "-O2";
    IntrinsicTable table;
    common::vector<Case> cases;
    common::vector<Digest> digests;
};

State state;

bool holds(const char *text, const char *part)
{
    return strstr(text, part) != nullptr;
}

/* the constants a constant parameter is tried with */
void constants_of(const IntrinsicParameter &parameter, common::vector<int> *out)
{
    if (parameter.scale) {
        for (int value = 1; value <= 8; value *= 2)
            out->push_back(value);
        return;
    }
    const int values = parameter.last - parameter.first + 1;
    if (values <= 32) {
        for (int value = 0; value < values; value++)
            out->push_back(parameter.first + value);
        return;
    }
    for (int i = 0; i < 24; i++)
        out->push_back(parameter.first + (i * 37 + 11) % values);
}

/* the statements that make the operands a0, a1, ... */
void operands_append(common::Buffer *out, const Intrinsic &intrinsic)
{
    int index = 0, pointers = 0;
    const bool anywhere = holds(intrinsic.name, "loadu") ||
                          holds(intrinsic.name, "storeu") ||
                          holds(intrinsic.name, "lddqu");
    for (const IntrinsicParameter &p : intrinsic.parameters) {
        const int at = index++;
        if (p.constant)
            continue;
        if (strchr(p.type, '*')) {
            buffer_format_append(out, "    %sa%d = (%s)(memory + %d);\n",
                                 p.type, at, p.type,
                                 1024 + 64 * pointers++ + anywhere);
            continue;
        }
        if (state.table.arm) {
            buffer_format_append(
                out, "    %s a%d; memcpy(&a%d, data[%d], sizeof a%d);\n",
                p.type, at, at, at % 6, at);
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

/* what digests the result `r`, or `low` its lower half */
void digest_append(common::Buffer *out, const Intrinsic &intrinsic, bool low)
{
    const char *type = intrinsic.result;
    const char *size = low ? "sizeof r / 2" : "sizeof r";
    if (state.table.arm) {
        const ArmType arm = arm_type_of(type);
        const bool floating = arm.kind == 'f' || arm.kind == 'b';
        if (floating && arm.bits == 16)
            buffer_format_append(out, "add_half(&r, %s, 0x%x);", size,
                                 arm.kind == 'f' ? 0x7c00U : 0x7f80U);
        else if (floating)
            buffer_format_append(out, "add_%s(&r, %s);",
                                 arm.bits == 32 ? "float" : "double", size);
        else
            buffer_format_append(out, "add(&r, %s);", size);
        return;
    }
    if (holds(intrinsic.name, "_rcp_") || holds(intrinsic.name, "_rsqrt_"))
        buffer_format_append(out, "add_near(&r, &a0, %s, %d);", size,
                             holds(intrinsic.name, "_rsqrt_"));
    else if (!strcmp(type, "float") || !strcmp(type, "__m128") ||
             !strcmp(type, "__m256"))
        buffer_format_append(out, "add_float(&r, %s);", size);
    else if (!strcmp(type, "double") || !strcmp(type, "__m128d") ||
             !strcmp(type, "__m256d"))
        buffer_format_append(out, "add_double(&r, %s);", size);
    else
        buffer_format_append(out, "add(&r, %s);", size);
}

/* `constants`: of its constant parameters, in order */
void call_append(common::Buffer *out, const Intrinsic &intrinsic,
                 const int *constants)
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
    for (const IntrinsicParameter &p : intrinsic.parameters) {
        if (index)
            buffer_format_append(out, ", ");
        if (p.constant)
            buffer_format_append(out, "%d", *constants++);
        else
            buffer_format_append(out, "a%d", index);
        index++;
    }
    buffer_format_append(out, "); ");
    if (value && compared)
        digest_append(out, intrinsic, intrinsic.note);
    buffer_format_append(out, " }\n");
}

void intrinsic_append(common::Buffer *out, const Intrinsic &intrinsic)
{
    buffer_format_append(out, "static void t%s(void)\n{\n", intrinsic.name);
    if (!state.table.arm &&
        (holds(intrinsic.name, "_rcp_") || holds(intrinsic.name, "_rsqrt_")))
        buffer_format_append(out, "    plain();\n");
    operands_append(out, intrinsic);
    bool writes = false;
    for (const IntrinsicParameter &p : intrinsic.parameters)
        writes |= strchr(p.type, '*') && !holds(p.type, "const ");
    /* (two constants at most: each value of one with each of the other) */
    std::array<common::vector<int>, 2> constants;
    int count = 0;
    for (const IntrinsicParameter &p : intrinsic.parameters)
        if (p.constant && count < 2)
            constants_of(p, &constants[static_cast<size_t>(count++)]);
    for (; count < 2; count++)
        constants[static_cast<size_t>(count)].push_back(0);
    for (const int first : constants[0])
        for (const int second : constants[1]) {
            const std::array both{first, second};
            call_append(out, intrinsic, both.data());
        }
    if (writes && !intrinsic.note)
        buffer_format_append(out, "    add(memory + 1024, 256);\n");
    buffer_format_append(out, "}\n");
}

char *program_text(const Case &one)
{
    common::Buffer out = {};
    buffer_string_append(&out, state.table.arm ? arm_includes : x86_includes);
    buffer_string_append(&out, prelude);
    for (int i = 0; i < one.count; i++)
        if (state.table.intrinsics[one.first + i].half == one.half)
            intrinsic_append(&out, state.table.intrinsics[one.first + i]);
    buffer_format_append(&out, "\nint main(int argc, char **argv)\n{\n    "
                               "(void)argv;\n    show = argc > 1;\n");
    for (int i = 0; i < one.count; i++) {
        const Intrinsic &intrinsic = state.table.intrinsics[one.first + i];
        if (intrinsic.half != one.half)
            continue;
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
    char *tag = text_format("%d%s%s%s", one.first, one.target,
                            one.half ? "+fp16" : "", one.cxx ? "-cxx" : "");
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
    const bool arm = state.table.arm;
    for (const char *directory : {"freestanding", arm ? "" : "x86", ""}) {
        a.push_back(text_dup("-isystem"));
        a.push_back(text_format("%s/%s", state.host.headers, directory));
    }
    const char *own = text_format("/usr/include/%s", state.host.triple);
    const char *common = "/usr/include";
    if (state.host.qemu) {
        own = state.host.arch_include;
        common = state.host.system_include;
    }
    for (const char *directory : {own, common}) {
        a.push_back(text_dup("-isystem"));
        a.push_back(text_dup(directory));
    }
    const bool feature = strcmp(one.target, "-") != 0;
    const char *needs = one.target;
    if (arm) {
        a.push_back(text_dup("--target=aarch64-linux-gnu"));
        /* clang has no name for frintts, which comes with Armv8.5 */
        const bool frint = !strcmp(needs, "+frintts");
        a.push_back(text_format(
            "-march=%s%s%s", frint ? "armv8.5-a" : "armv8-a",
            feature && !frint ? needs : "", one.half ? "+fp16" : ""));
        needs = text_format("%s%s", feature ? needs + 1 : "",
                            one.half ? (feature ? ",fp16" : "fp16") : "");
    } else if (feature) {
        a.push_back(text_format("-m%s", needs));
    }
    a.push_back(text_dup(state.level));
    a.push_back(text_dup("-c"));
    a.push_back(source);
    a.push_back(text_dup("-o"));
    a.push_back(object);
    char *err = nullptr;
    if (compile_capture(state.host.source_root, a.data(),
                        static_cast<int>(a.size()), &err, nullptr))
        return text_format("%.1500s", text_or_empty(err));
    if ((feature || one.half) && !state.host.qemu &&
        host_cpu_first_missing(needs))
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

/* `name`: of the suite and of its directory; `table` and `digests` below src/ */
int run_headers(const char *name, const char *table, const char *digests,
                const Host &h, const Options &o)
{
    host_cpu_override(o.cpu_mask, o.cpu_claim);
    state.host = h;
    state.level = o.level;
    char *text =
        file_text(text_format("%s/src/%s", h.source_root, table), nullptr);
    char *recorded =
        file_text(text_format("%s/src/%s", h.source_root, digests), nullptr);
    if (!text || !recorded) {
        fprintf(stderr, "%s: no table or no digests\n", name);
        return 2;
    }
    if (const char *why = intrinsic_table_read(text, &state.table)) {
        fprintf(stderr, "%s: %s: %s\n", name, table, why);
        return 2;
    }
    for (char *line = nullptr; (line = strsep(&recorded, "\n"));) {
        if (!*line || *line == '#')
            continue;
        Digest &digest = state.digests.emplace_back();
        digest.name = strsep(&line, " ");
        digest.value = strtoull(text_or_empty(line), nullptr, 16);
    }
    mkdir(text_format("%s/build", h.source_root), 0777);
    state.work =
        text_format("%s/build/vtest-%s%s", h.source_root, name, o.level);
    mkdir(state.work, 0777);
    Collector collector;
    for (const bool cxx : {false, true})
        for (const IntrinsicHeader &header : state.table.headers)
            for (const IntrinsicSection &section : header.sections)
                for (int from = 0; from < section.count; from += case_limit)
                    for (const bool half : {false, true}) {
                        Case one = {.first = section.first + from,
                                    .count = section.count - from,
                                    .target = section.target,
                                    .cxx = cxx,
                                    .half = half};
                        one.count = std::min(one.count, case_limit);
                        int count = 0;
                        for (int i = 0; i < one.count; i++)
                            count +=
                                state.table.intrinsics[one.first + i].half ==
                                half;
                        if (!count)
                            continue;
                        state.cases.push_back(one);
                        collector.test(text_format(
                            "%s %s%s from %s (%d intrinsics)",
                            cxx ? "c++" : "c", section.target,
                            half ? " +fp16" : "",
                            state.table.intrinsics[one.first].name, count));
                    }
    return collector_run(name, collector, judge, nullptr, o, true);
}

int run_x86_headers(const Host &h, const Options &o)
{
    if (!host_has_runtime(h) || strcmp(h.cpu, "x86_64") != 0) {
        fprintf(stderr, "x86-headers: needs x86-64 Linux with glibc\n");
        return 0;
    }
    return run_headers("x86-headers", "headers/x86-intrinsics.txt",
                       "test/x86intrinsics/header-digests.txt", h, o);
}

int run_arm_headers(const Host &h, const Options &o)
{
    /* (the programs are Linux's: macOS's headers and loader are not theirs) */
    if (!host_has_native_runtime(h) || strcmp(h.cpu, "aarch64") != 0 ||
        !strcmp(h.os, "darwin")) {
        fprintf(stderr, "arm-headers: needs arm64 Linux with glibc, or qemu's "
                        "user mode (--qemu)\n");
        return 0;
    }
    state.table.arm = true;
    return run_headers("arm-headers", "headers/arm-intrinsics.txt",
                       "test/a64intrinsics/header-digests.txt", h, o);
}

Suite x86_headers_suite = {
    .name = "x86-headers",
    .covers = "src/headers/x86-intrinsics.txt src/headers/x86",
    .about = "every x86 intrinsic of vroom's headers, on pseudo-random "
             "operands, against recorded results",
    .run = run_x86_headers};
Suite arm_headers_suite = {
    .name = "arm-headers",
    .covers = "src/headers/arm-intrinsics.txt src/headers/arm_neon.h "
              "src/headers/arm_acle.h",
    .about = "every arm64 intrinsic of vroom's headers, on pseudo-random "
             "operands, against recorded results",
    .run = run_arm_headers};
SuiteRegistration x86_headers_registration(&x86_headers_suite);
SuiteRegistration arm_headers_registration(&arm_headers_suite);

} // namespace

} // namespace vtest_suite
