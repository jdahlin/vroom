/*
 * Host dispatch: the CRC32C and lexer SIMD paths are chosen at run time (VCC_CRC, VCC_LEX_SIMD); every
 * combination must give the same CRC and intern-hash output, the same -E -P text and the same object.  The
 * probe is compiled by v++ itself (the self-host path), linked against glibc by vlink and run natively; the
 * CRC word helpers must lower without spills and crc_pair_hw must hold both CRC updates inline.  (The
 * emulated baseline CPUs of the Python's --qemu are not run.)
 */
#include "check.h"
#include "collector.h"
#include "native.h"
#include "regex.h"
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>

namespace vtest_suite
{

namespace
{

const char *const probe_source = R"VPROBE(
#include "port/crc32c.h"
#include "port/intern.h"
#include <assert.h>
#include <stdio.h>
static unsigned ref(unsigned h, unsigned long long w, int n) {
    for (int j=0; j<n; j++,w>>=8) {
        h ^= (unsigned char)w;
        for (int k=0;k<8;k++) h=(h>>1)^((0u-(h&1))&0x82f63b78u);
    }
    return h;
}
int main(void) {
    unsigned h=~0u; const char *s="123456789";
    for (int i=0;i<9;i++) h=port::crc32cb(h,s[i]);
    assert((h^~0u)==0xe3069283u);
    unsigned long long x=1;
    for (int i=0;i<10000;i++) {
        x=x*6364136223846793005ull+1;
        h=(unsigned)(x>>32);
        assert(port::crc32cb(h,(unsigned char)x)==ref(h,x,1));
        assert(port::crc32cd(h,x)==ref(h,x,8));
        assert(port::crc32c_pair(h,x,~x)==ref(ref(h,x,8),~x,8));
    }
    char text[544]; for (int i=0;i<544;i++) text[i]=(char)(i*13);
    for (int n=0;n<=512;n++) printf("%08x\n",port::intern_hash(text,n));
}
)VPROBE";

/* the fixture: the work directory of the compiled probes */
struct Context {
    Host host = {};
    char *root = nullptr, *work = nullptr;
};

Host suite_host; /* (the suite's host: the setup of `workspace` reads it) */
FixtureRef<Context> workspace;

const char *workspace_up(FixtureFrame &, Context &context)
{
    context.host = suite_host;
    context.root = text_dup(suite_host.source_root);
    mkdir(text_format("%s/build", context.root), 0777);
    context.work = text_format("%s/build/vtest-host-dispatch", context.root);
    mkdir(context.work, 0777);
    return nullptr;
}

char *write_file(const char *path, const char *text, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return text_format("cannot write %s", path);
    fwrite(text, 1, n, f);
    fclose(f);
    return nullptr;
}

/* libc++'s headers (what the C++ front end compiles against), then the C library's */
void add_system_includes(common::vector<char *> *a)
{
    if (file_exists("/usr/include/c++/v1")) {
        a->push_back(text_dup("-nostdinc++"));
        a->push_back(text_dup("-isystem"));
        a->push_back(text_dup("/usr/include/c++/v1"));
    }
    a->push_back(text_dup("-isystem"));
    a->push_back(text_dup("/usr/include/x86_64-linux-gnu"));
    a->push_back(text_dup("-isystem"));
    a->push_back(text_dup("/usr/include"));
}

char *repeated(int n, char c)
{
    char *s = static_cast<char *>(malloc(static_cast<size_t>(n) + 1));
    memset(s, c, static_cast<size_t>(n));
    s[n] = 0;
    return s;
}

/* the probe's input: comments and strings of lengths around every SIMD block size */
char *input_text()
{
    common::vector<char> out;
    const std::array<int, 12> lengths = {15, 16, 17, 31,  32,  33,
                                         63, 64, 65, 127, 128, 129};
    for (int n : lengths) {
        char *line = text_format("/*%s*/\nconst char *s%d=\"%s\\\"\";\n",
                                 repeated(n, 'x'), n, repeated(n, 'y'));
        for (const char *p = line; *p; p++)
            out.push_back(*p);
    }
    const char *tail = "int f(int x) { return x * 7 + (x >> 2); }\n";
    for (const char *p = tail; *p; p++)
        out.push_back(*p);
    out.push_back(0);
    return text_dup(&out[0]);
}

/* v++ with flags: -S text into *assembly, stderr into *diagnostics */
char *compile_source(const Context *c, const char *mode, const char *source,
                     const char *output, bool cxx, char **diagnostics)
{
    common::vector<char *> a;
    a.push_back(text_dup("--target=x86_64-linux-gnu"));
    if (cxx) {
        a.push_back(text_dup("-O2"));
        a.push_back(text_dup("-D_GNU_SOURCE"));
        a.push_back(text_format("-I%s/src/include", c->root));
        a.push_back(text_format("-I%s/src/include/host-posix", c->root));
        a.push_back(text_dup("-isystem"));
        a.push_back(text_dup(c->host.headers));
        add_system_includes(&a);
        a.push_back(text_dup("-x"));
        a.push_back(text_dup("c++"));
        a.push_back(text_dup("-std=gnu++23"));
        a.push_back(text_dup("-fno-exceptions"));
    }
    a.push_back(text_dup(mode));
    a.push_back(text_dup(source));
    a.push_back(text_dup("-o"));
    a.push_back(text_dup(output));
    char *err = nullptr;
    if (compile_capture(c->root, a.data(), static_cast<int>(a.size()), &err,
                        nullptr))
        return text_format("%s %s: %.600s", mode, source, text_or_empty(err));
    if (diagnostics)
        *diagnostics = err;
    return nullptr;
}

/* run the child: set the variables, compile -E -P and -c, run the probe; the bytes go to a file */
[[noreturn]] void combo_child(const Context *c, const char *crc,
                              const char *simd, const char *input,
                              const char *image, const char *prefix)
{
    setenv("VCC_CRC", crc, 1);
    setenv("VCC_LEX_SIMD", simd, 1);
    char *crc_out = text_format("%s-crc", prefix);
    NativeResult r;
    native_run(image, crc_out, &r);
    int status = r.exit_code;
    common::vector<char *> a;
    a.push_back(text_dup("--target=x86_64-linux-gnu"));
    a.push_back(text_dup("-E"));
    a.push_back(text_dup("-P"));
    a.push_back(text_dup(input));
    a.push_back(text_dup("-o"));
    a.push_back(text_format("%s-pp", prefix));
    char *err = nullptr;
    status |= compile_capture(c->root, a.data(), static_cast<int>(a.size()),
                              &err, nullptr);
    common::vector<char *> b;
    b.push_back(text_dup("--target=x86_64-linux-gnu"));
    b.push_back(text_dup("-c"));
    b.push_back(text_dup(input));
    b.push_back(text_dup("-o"));
    b.push_back(text_format("%s-object", prefix));
    status |= compile_capture(c->root, b.data(), static_cast<int>(b.size()),
                              &err, nullptr);
    _exit(status != 0);
}

bool same_file(const char *x, const char *y)
{
    size_t nx = 0, ny = 0;
    char *tx = file_text(x, &nx);
    char *ty = file_text(y, &ny);
    return tx && ty && nx == ny && !memcmp(tx, ty, nx);
}

char *judge(void *, const Instance &instance)
{
    const Context *c = &instance.get(workspace);
    char *why = nullptr;
    /* CRC word helpers: spill-free, both updates inline in crc_pair_hw */
    char *crc_source = text_format("%s/src/port/crc32c.cpp", c->root);
    char *asm_path = text_format("%s/crc32c.s", c->work);
    Capture cap;
    capture_begin(&cap);
    char *compiled_why = nullptr;
    {
        common::vector<char *> a;
        a.push_back(text_dup("--target=x86_64-linux-gnu"));
        a.push_back(text_dup("-O2"));
        a.push_back(text_dup("-fvir-report"));
        a.push_back(text_dup("-fvir-check"));
        a.push_back(text_dup("-D_GNU_SOURCE"));
        a.push_back(text_format("-I%s/src/include", c->root));
        a.push_back(text_format("-I%s/src/include/host-posix", c->root));
        a.push_back(text_dup("-isystem"));
        a.push_back(text_dup(c->host.headers));
        add_system_includes(&a);
        a.push_back(text_dup("-x"));
        a.push_back(text_dup("c++"));
        a.push_back(text_dup("-std=gnu++23"));
        a.push_back(text_dup("-fno-exceptions"));
        a.push_back(text_dup("-S"));
        a.push_back(crc_source);
        a.push_back(text_dup("-o"));
        a.push_back(asm_path);
        char *err = nullptr;
        if (compile_capture(c->root, a.data(), static_cast<int>(a.size()), &err,
                            nullptr))
            compiled_why =
                text_format("crc32c.cpp: %.600s", text_or_empty(err));
    }
    char *out = nullptr, *errs = nullptr;
    size_t outn = 0, errn = 0;
    capture_end(&cap, &out, &outn, &errs, &errn);
    if (compiled_why)
        return compiled_why;
    if (!regex_search(
            regex_compile("crc_word_hw\\w*: lowered, 0 spills", nullptr), errs,
            errn))
        return text_format("CRC word helper did not lower spill-free:\n%.600s",
                           errs);
    size_t an = 0;
    char *assembly = file_text(asm_path, &an);
    char *body = asm_function_body(assembly, "_ZN4portL11crc_pair_hwEjmm");
    if (!body)
        return text_dup("no crc_pair_hw in the assembly");
    int crcs = 0;
    for (const char *p = body; (p = strstr(p, "crc32q")); p++)
        crcs++;
    if (crcs != 2 || strstr(body, "\tcall") || strstr(body, "\tjmp"))
        return text_format(
            "expected both CRC updates inline in crc_pair_hw:\n%s", body);
    /* the probe, linked with the host's other sources */
    char *probe = text_format("%s/crc.cpp", c->work);
    if ((why = write_file(probe, probe_source, strlen(probe_source))))
        return why;
    common::vector<char *> objects;
    const std::array<const char *, 5> others = {
        "src/port/intern.cpp", "src/common/fail.cpp", "src/port/failure.cpp",
        "src/port/job-regions.cpp", "src/port/reserve.cpp"};
    char *o0 = text_format("%s/crc32c.o", c->work);
    if ((why = compile_source(c, "-c", asm_path, o0, false, nullptr)))
        return why;
    objects.push_back(o0);
    char *p0 = text_format("%s/probe.o", c->work);
    if ((why = compile_source(c, "-c", probe, p0, true, nullptr)))
        return why;
    objects.push_back(p0);
    for (int i = 0; i < 5; i++) {
        char *src =
            text_format("%s/%s", c->root, others[static_cast<size_t>(i)]);
        char *o = text_format("%s/dep%d.o", c->work, i);
        if ((why = compile_source(c, "-c", src, o, true, nullptr)))
            return why;
        objects.push_back(o);
    }
    NativeResult r = native_link_and_run(
        c->host, c->work, "crc", objects.data(),
        static_cast<int>(objects.size()), nullptr, 0, false);
    if (r.why)
        return r.why;
    if (r.exit_code)
        return text_format("probe exited %d: %.300s", r.exit_code, r.output);
    char *image = text_format("%s/crc.exe", c->work);
    char *input = text_format("%s/input.c", c->work);
    char *text = input_text();
    if ((why = write_file(input, text, strlen(text))))
        return why;
    const std::array<const char *, 2> crcs_modes = {"software", "auto"};
    const std::array<const char *, 3> simds = {"scalar", "avx2", "auto"};
    int n = 0;
    char *base = nullptr;
    for (const char *crc : crcs_modes)
        for (const char *simd : simds) {
            char *prefix = text_format("%s/combo%d", c->work, n++);
            pid_t child = fork();
            if (child == 0)
                combo_child(c, crc, simd, input, image, prefix);
            int ws = 0;
            waitpid(child, &ws, 0);
            if (!WIFEXITED(ws) || WEXITSTATUS(ws))
                return text_format("%s/%s: a run failed", crc, simd);
            if (!base) {
                base = prefix;
                continue;
            }
            for (const char *kind : {"crc", "pp", "object"})
                if (!same_file(text_format("%s-%s", base, kind),
                               text_format("%s-%s", prefix, kind)))
                    return text_format("%s/%s: %s differs", crc, simd, kind);
        }
    return nullptr;
}

int run_suite(const Host &h, const Options &o)
{
    if (!host_has_runtime(h)) {
        fprintf(stderr, "host-dispatch: needs x86-64 Linux with glibc\n");
        return 0;
    }
    suite_host = h;
    Collector collector;
    workspace = collector.fixtures().add<Context, workspace_up>("workspace",
                                                                FixtureSuite);
    collector.test("crc-and-lexer-combinations").uses({workspace});
    return collector_run("host-dispatch", collector, judge, nullptr, o, true);
}

Suite dispatch_suite = {.name = "host-dispatch",
                        .about =
                            "CRC32C and lexer SIMD paths give identical output",
                        .run = run_suite};
SuiteRegistration dispatch_registration(&dispatch_suite);

} // namespace

} // namespace vtest_suite
