/*
 * vlink's x86-64 and arm64 dynamic executables against glibc (src/test/vlink-dyn): every C file compiled by v++ in five
 * modes (-fPIE -pie; -fno-pic -no-pie with copy relocations and canonical PLT entries; -fPIE -pie -z now;
 * -fPIC -pie; -fPIE -ffunction-sections -pie -rdynamic --gc-sections), linked by vlink with the host's C
 * runtime, run: the exit status is 0 and the output is NAME.expected, or NAME.expected-MODE when the mode changes it (what clang + ld.lld's program printed, taken
 * once), the image has no DT_TEXTREL and names libc.so.6 in DT_NEEDED.  On an arm64 target (a native arm64 host,
 * or VTEST_QEMU=1 on another CPU: the image runs under qemu-aarch64, not on arm64 hardware) the same files
 * run, and NAME.aarch64.expected[-MODE] replaces the expectation where the arm64 program prints something
 * else; NAME.aarch64.c files are arm64's alone.  A NAME.cpp is linked with the system's libstdc++ too.
 */
#include "check.h"
#include "collector.h"
#include "native.h"
#include <array>
#include <elf.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

namespace vtest_suite
{

namespace
{

struct Mode {
    const char *name;
    std::array<const char *, 2> compile;
    bool pie;
    std::array<const char *, 3> link;
    bool
        static_link; /* -static against libc.a (ifuncs through IRELATIVE, TLS set up by libc) */
};

const std::array<Mode, 8> modes = {{
    {.name = "pie",
     .compile = {"-fPIE", ""},
     .pie = true,
     .link = {"", "", ""}},
    {.name = "nopie",
     .compile = {"-fno-pic", ""},
     .pie = false,
     .link = {"", "", ""}},
    {.name = "now",
     .compile = {"-fPIE", ""},
     .pie = true,
     .link = {"-z", "now", ""}},
    {.name = "pic",
     .compile = {"-fPIC", ""},
     .pie = true,
     .link = {"", "", ""}},
    {.name = "rdyn",
     .compile = {"-fPIE", "-ffunction-sections"},
     .pie = true,
     .link = {"--export-dynamic", "--gc-sections", ""}},
    {.name = "dynlist", /* --dynamic-list=exported.list: listed_* only */
     .compile = {"-fPIE", ""},
     .pie = true,
     .link = {"", "", ""}},
    {.name = "dynsym", /* the same names by --export-dynamic-symbol, globs */
     .compile = {"-fPIE", ""},
     .pie = true,
     .link = {"--export-dynamic-symbol=listed_one", "--export-dynamic-symbol",
              "listed_t*"}},
    {.name = "static",
     .compile = {"-fno-pic", ""},
     .pie = false,
     .link = {"", "", ""},
     .static_link = true},
}};

/* the fixture: the host and the work directory the programs are linked in */
struct Context {
    Host host = {};
    char *root = nullptr, *work = nullptr;
};

Host suite_host;
FixtureRef<Context> workspace;

const char *workspace_up(FixtureFrame &, Context &c)
{
    c.host = suite_host;
    c.root = text_dup(suite_host.source_root);
    mkdir(text_format("%s/build", c.root), 0777);
    c.work = text_format("%s/build/vtest-vlink-dyn", c.root);
    mkdir(c.work, 0777);
    return nullptr;
}

/* the file offset of a virtual address, by the PT_LOAD headers; -1 outside */
long file_offset(const char *image, size_t size, unsigned long address)
{
    const auto eh = load_at<Elf64_Ehdr>(image, 0);
    for (int i = 0; i < eh.e_phnum; i++) {
        const auto ph = load_at<Elf64_Phdr>(
            image, eh.e_phoff + static_cast<size_t>(i) * eh.e_phentsize);
        if (ph.p_type == PT_LOAD && address >= ph.p_vaddr &&
            address < ph.p_vaddr + ph.p_filesz &&
            ph.p_offset + (address - ph.p_vaddr) < size)
            return static_cast<long>(ph.p_offset + (address - ph.p_vaddr));
    }
    return -1;
}

/* null when the dynamic section is as an executable of glibc's should be, else why not */
char *check_dynamic(const char *image, size_t size)
{
    if (size < sizeof(Elf64_Ehdr) || memcmp(image, ELFMAG, SELFMAG))
        return text_dup("not an ELF image");
    const auto eh = load_at<Elf64_Ehdr>(image, 0);
    Elf64_Phdr dynamic = {};
    bool has_dynamic = false;
    for (int i = 0; i < eh.e_phnum; i++) {
        const auto ph = load_at<Elf64_Phdr>(
            image, eh.e_phoff + static_cast<size_t>(i) * eh.e_phentsize);
        if (ph.p_type == PT_DYNAMIC) {
            dynamic = ph;
            has_dynamic = true;
        }
    }
    if (!has_dynamic)
        return text_dup("no PT_DYNAMIC");
    size_t count = dynamic.p_filesz / sizeof(Elf64_Dyn);
    unsigned long strtab = 0;
    for (size_t i = 0; i < count; i++) {
        const auto entry =
            load_at<Elf64_Dyn>(image, dynamic.p_offset + i * sizeof(Elf64_Dyn));
        if (entry.d_tag == DT_NULL)
            break;
        if (entry.d_tag == DT_TEXTREL)
            return text_dup("DT_TEXTREL");
        if (entry.d_tag == DT_FLAGS && (entry.d_un.d_val & DF_TEXTREL))
            return text_dup("DT_FLAGS has DF_TEXTREL");
        if (entry.d_tag == DT_STRTAB)
            strtab = entry.d_un.d_ptr;
    }
    long base = file_offset(image, size, strtab);
    if (base < 0)
        return text_dup("no string table");
    for (size_t i = 0; i < count; i++) {
        const auto entry =
            load_at<Elf64_Dyn>(image, dynamic.p_offset + i * sizeof(Elf64_Dyn));
        if (entry.d_tag == DT_NULL)
            break;
        if (entry.d_tag == DT_NEEDED &&
            !strcmp(image + base + entry.d_un.d_val, "libc.so.6"))
            return nullptr;
    }
    return text_dup("libc.so.6 is not in DT_NEEDED");
}

/* null when the image is a static executable (no PT_INTERP, no PT_DYNAMIC), else why not */
char *check_static(const char *image, size_t size)
{
    if (size < sizeof(Elf64_Ehdr) || memcmp(image, ELFMAG, SELFMAG))
        return text_dup("not an ELF image");
    const auto eh = load_at<Elf64_Ehdr>(image, 0);
    for (int i = 0; i < eh.e_phnum; i++) {
        const auto ph = load_at<Elf64_Phdr>(
            image, eh.e_phoff + static_cast<size_t>(i) * eh.e_phentsize);
        if (ph.p_type == PT_INTERP || ph.p_type == PT_DYNAMIC)
            return text_dup("a static image has a PT_INTERP or PT_DYNAMIC");
    }
    return nullptr;
}

char *judge(void *, const Instance &instance)
{
    const Context *c = &instance.get(workspace);
    const char *program = instance.test;
    const char *mode_name = instance.value("mode");
    const Mode *chosen = nullptr;
    for (const Mode &candidate : modes)
        if (!strcmp(candidate.name, mode_name))
            chosen = &candidate;
    const Mode &m = *chosen;
    char *tag = text_format("%s-%s", program, m.name);
    char *obj = text_format("%s/%s.o", c->work, tag);
    common::vector<char *> a;
    a.push_back(text_format("--target=%s", c->host.triple));
    if (!strcmp(c->host.cpu, "aarch64")) {
        /* the target's glibc headers (host.cpp: the sysroot's, else this system's) */
        a.push_back(text_dup("-isystem"));
        a.push_back(text_format("%s/freestanding", c->host.headers));
        a.push_back(text_dup("-isystem"));
        a.push_back(text_dup(c->host.arch_include));
        a.push_back(text_dup("-isystem"));
        a.push_back(text_dup(c->host.system_include));
    }
    a.push_back(text_dup("-O1"));
    a.push_back(text_dup("-c"));
    for (const char *f : m.compile)
        if (*f)
            a.push_back(text_dup(f));
    char *source = text_format("%s/src/test/vlink-dyn/%s.c", c->root, program);
    const bool is_cxx = !file_exists(source);
    if (is_cxx)
        source = text_format("%spp", source);
    a.push_back(source);
    a.push_back(text_dup("-o"));
    a.push_back(obj);
    char *err = nullptr;
    if (compile_capture(c->root, a.data(), static_cast<int>(a.size()), &err,
                        nullptr))
        return text_format("compile: %.300s", text_or_empty(err));
    /* a shared object beside the program (NAME-lib.c, always -fPIC), which it loads by the image's directory, or
       is linked against (a program named *imported*) */
    common::vector<char *> inputs;
    inputs.push_back(obj);
    char *lib_source =
        text_format("%s/src/test/vlink-dyn/%s-lib.c", c->root, program);
    if (file_exists(lib_source)) {
        char *lib_object = text_format("%s/%s-lib.o", c->work, tag);
        common::vector<char *> b;
        b.push_back(text_format("--target=%s", c->host.triple));
        b.push_back(text_dup("-O1"));
        b.push_back(text_dup("-fPIC"));
        b.push_back(text_dup("-c"));
        b.push_back(lib_source);
        b.push_back(text_dup("-o"));
        b.push_back(lib_object);
        char *lib_err = nullptr;
        if (compile_capture(c->root, b.data(), static_cast<int>(b.size()),
                            &lib_err, nullptr))
            return text_format("compile lib: %.300s", text_or_empty(lib_err));
        char *lib = text_format("%s/%s-lib.so", c->work, tag);
        if (char *why =
                native_link_shared(c->host, c->work, lib, &lib_object, 1))
            return why;
        if (strstr(program, "imported"))
            inputs.push_back(lib);
    }
    common::vector<char *> extra;
    for (const char *f : m.link)
        if (*f)
            extra.push_back(text_dup(f));
    if (std::ssize(inputs) > 1) {
        extra.push_back(text_dup("-rpath"));
        extra.push_back(c->work);
    }
    if (is_cxx)
        extra.push_back(c->host.libstdcxx);
    if (!strcmp(m.name, "dynlist"))
        extra.push_back(text_format(
            "--dynamic-list=%s/src/test/vlink-dyn/exported.list", c->root));
    NativeResult r = native_link_and_run(
        c->host, c->work, tag, inputs.data(), static_cast<int>(inputs.size()),
        extra.data(), static_cast<int>(extra.size()), m.pie, m.static_link);
    if (r.why)
        return r.why;
    if (r.exit_code)
        return text_format("exit %d: %.300s", r.exit_code, r.output);
    size_t n = 0;
    std::array<char *, 4> candidates = {
        text_format("%s/src/test/vlink-dyn/%s.%s.expected-%s", c->root, program,
                    c->host.cpu, m.name),
        text_format("%s/src/test/vlink-dyn/%s.%s.expected", c->root, program,
                    c->host.cpu),
        text_format("%s/src/test/vlink-dyn/%s.expected-%s", c->root, program,
                    m.name),
        text_format("%s/src/test/vlink-dyn/%s.expected", c->root, program)};
    char *expected_path = candidates[3];
    for (char *candidate : candidates)
        if (file_exists(candidate)) {
            expected_path = candidate;
            break;
        }
    char *expected = file_text(expected_path, &n);
    if (!expected || strlen(r.output) != n || memcmp(r.output, expected, n))
        return text_format("output differs: %.200s", r.output);
    size_t size = 0;
    char *image = file_text(text_format("%s/%s.exe", c->work, tag), &size);
    if (!image)
        return text_dup("no image");
    if (m.static_link)
        return check_static(image, size);
    return check_dynamic(image, size);
}

int run_suite(const Host &h, const Options &o)
{
    if (!host_has_native_runtime(h) || !h.scrt1 || !h.crtbegin_s ||
        !h.crtend_s) {
        fprintf(stderr, "vlink-dyn: needs x86-64 or arm64 Linux with glibc "
                        "(PIE runtime files)\n");
        return 0;
    }
    suite_host = h;
    Collector collector;
    workspace = collector.fixtures().add<Context, workspace_up>("workspace",
                                                                FixtureSuite);
    std::array<const char *, 2> suffixes = {".c", ".cpp"};
    common::vector<char *> files;
    files_below(text_format("%s/src/test/vlink-dyn", h.source_root),
                suffixes.data(), static_cast<int>(suffixes.size()), &files);
    common::vector<const char *> mode_names;
    for (const Mode &m : modes)
        mode_names.push_back(m.name);
    for (int i = 0; i < std::ssize(files); i++) {
        char *program = text_dup(files[i]);
        *strrchr(program, '.') = 0;
        const bool is_cxx = strstr(files[i], ".cpp") != nullptr;
        if (is_cxx && !h.libstdcxx) {
            collector.drop(text_format("%s: needs libstdc++.so.6", program));
            continue;
        }
        /* NAME.aarch64.c: another target's program is not ours */
        if (strstr(program, ".aarch64") && strcmp(h.cpu, "aarch64"))
            continue;
        if (strstr(program, ".x86_64") && strcmp(h.cpu, "x86_64"))
            continue;
        /* NAME-lib.c: the shared object of NAME, built by its judge */
        if (strstr(program, "-lib"))
            continue;
        Test &test = collector.test(program)
                         .parametrize("mode", mode_names.data(),
                                      static_cast<int>(mode_names.size()))
                         .uses({workspace});
        for (const Mode &m : modes) {
            /* dlsym needs the loader */
            if (m.static_link && strstr(program, "shared"))
                test.exclude({{.axis = "mode", .value = m.name}},
                             "a static image has no dlsym");
            else if (m.static_link && (is_cxx || strstr(program, "imported")))
                test.exclude({{.axis = "mode", .value = m.name}},
                             "a static link of a shared object is an error");
            else if (m.static_link &&
                     (!h.libc_a || !h.crtbegin_t || !h.libgcc_eh ||
                      strstr(program, "canon") || strstr(program, "rdynamic")))
                test.exclude({{.axis = "mode", .value = m.name}},
                             "no static glibc here, or not a static program");
        }
    }
    return collector_run("vlink-dyn", collector, judge, nullptr, o, true);
}

Suite dyn_suite = {.name = "vlink-dyn",
                   .covers = "src/ld",
                   .about = "vlink's dynamic executables run against glibc",
                   .run = run_suite};
SuiteRegistration dyn_registration(&dyn_suite);

} // namespace

} // namespace vtest_suite
