/*
 * The vlink-msvc-cmdline suite: vlink in link.exe mode (/OUT:, /SUBSYSTEM:, ... @file.rsp) on small
 * MSVC-target objects, no Windows needed (was src/scripts/vlink-msvc-cmdline.py).  Collection assembles the
 * objects with clang (-target x86_64-pc-windows-msvc) and a library with llvm-ar into
 * OUTDIR/vlink-msvc-cmdline; a case links with vlink as a program of its own and checks the effect of
 * the option on the image, which this file reads itself (the PE headers: subsystem, stack,
 * characteristics, sections, export directory).  Six cases also link with lld-link, the reference for
 * link.exe's command line.  Without clang and llvm-ar the suite has no cases; without lld-link
 * those six drop.
 */
#include "check.h"
#include "collector.h"
#include "port/tree.h"
#include <array>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <host/posix.h>
#include "port/process.h"

namespace vtest_suite
{

namespace
{

struct Pe {
    bool ok = false;
    uint16_t characteristics = 0, dll_characteristics = 0, subsystem = 0;
    uint64_t stack_reserve = 0;
    uint32_t export_size = 0;
    common::vector<char *> sections;
    char *bytes = nullptr;
    size_t length = 0;
};

constexpr uint16_t file_dll = 0x2000, dynamic_base = 0x40;

void pe_read(const char *path, Pe *pe)
{
    pe->bytes = file_text(path, &pe->length);
    if (!pe->bytes || pe->length < 0x40 || memcmp(pe->bytes, "MZ", 2))
        return;
    size_t at = load_at<uint32_t>(pe->bytes, 0x3c);
    if (at + 24 > pe->length || memcmp(pe->bytes + at, "PE\0\0", 4))
        return;
    size_t coff = at + 4;
    auto sections = load_at<uint16_t>(pe->bytes, coff + 2);
    auto optional_size = load_at<uint16_t>(pe->bytes, coff + 16);
    pe->characteristics = load_at<uint16_t>(pe->bytes, coff + 18);
    size_t opt = coff + 20;
    if (opt + 112 + 8 > pe->length ||
        load_at<uint16_t>(pe->bytes, opt) != 0x20b)
        return;
    pe->subsystem = load_at<uint16_t>(pe->bytes, opt + 68);
    pe->dll_characteristics = load_at<uint16_t>(pe->bytes, opt + 70);
    pe->stack_reserve = load_at<uint64_t>(pe->bytes, opt + 72);
    pe->export_size = load_at<uint32_t>(pe->bytes, opt + 112 + 4);
    size_t table = opt + optional_size;
    for (int i = 0;
         i < sections && table + 40 * static_cast<size_t>(i + 1) <= pe->length;
         i++)
        pe->sections.push_back(text_format(
            "%.8s", pe->bytes + table + 40 * static_cast<size_t>(i)));
    pe->ok = true;
}

bool pe_has_section(const Pe &pe, const char *name)
{
    for (int i = 0; i < std::ssize(pe.sections); i++)
        if (!strcmp(pe.sections[i], name))
            return true;
    return false;
}

bool contains(const char *bytes, size_t length, const char *needle, size_t n)
{
    for (size_t i = 0; i + n <= length; i++)
        if (!memcmp(bytes + i, needle, n))
            return true;
    return false;
}

struct Fixture {
    char *dir = nullptr;
    char *vlink = nullptr;
    char *vtest = nullptr;
    char *lld_link = nullptr;
    char *main_obj = nullptr, *undef_obj = nullptr, *use_lib = nullptr,
         *dirlib = nullptr;
    char *libs = nullptr;
};

Fixture
    fx; /* set up by the `workspace` fixture, in the supervising process (the judges below read it in their forks) */
Options suite_options;
FixtureRef<Fixture> workspace;

struct Result {
    int status = 0;
    char *err = nullptr;
};

/* the output file of a link is NAME in the directory; ARGS is the shell text after /nologo and /OUT: */
Result run_linker(const char *linker, const char *out, const char *args,
                  const char *env = "")
{
    Result r;
    char *errfile = text_format("%s/%s.err", fx.dir, out);
    char *command = text_format("%s%s /nologo /OUT:%s/%s %s >/dev/null 2>'%s'",
                                env, linker, fx.dir, out, args, errfile);
    int raw = system(command);
    r.status = -1;
    if (raw != -1 && WIFEXITED(raw))
        r.status = WEXITSTATUS(raw);
    size_t n = 0;
    r.err = file_text(errfile, &n);
    if (!r.err)
        r.err = text_dup("");
    return r;
}

Result vl(const char *out, const char *args, const char *env = "")
{
    return run_linker(fx.vlink, out, args, env);
}

char *no(const char *name, const char *what, const char *detail = "")
{
    return text_format("%s: %s %s", name, what, detail);
}

char *path_of(const char *name)
{
    return text_format("%s/%s", fx.dir, name);
}

constexpr const char *same_options =
    "/BREPRO /SUBSYSTEM:CONSOLE /ENTRY:mainCRTStartup";

/* each of these links, and lld-link's accepts the same command line */
char *links_with_both(const char *tag, const char *extra)
{
    Result a = vl(text_format("v-%s.exe", tag),
                  text_format("%s %s '%s'", same_options, extra, fx.main_obj));
    Result b = run_linker(fx.lld_link, text_format("l-%s.exe", tag),
                          text_format("%s %s /timestamp:0 '%s'", same_options,
                                      extra, fx.main_obj));
    if (a.status || b.status)
        return text_format("%s: links with vlink and lld-link: %s%s", tag,
                           a.err, b.err);
    return nullptr;
}

char *case_merge(const char *name)
{
    char *bad = links_with_both("merge", "/MERGE:.rtc=.rdata");
    if (bad)
        return bad;
    Pe pe;
    pe_read(path_of("v-merge.exe"), &pe);
    if (!pe.ok || pe_has_section(pe, ".rtc") ||
        !contains(pe.bytes, pe.length, "\x01\x02\x03\x04", 4))
        return no(name, "/MERGE:.rtc=.rdata has no effect");
    return nullptr;
}

char *case_subsystem(const char *name)
{
    Result r = vl(
        "sub.exe",
        text_format(
            "/SUBSYSTEM:WINDOWS,6.00 /ENTRY:mainCRTStartup /STACK:4194304 '%s'",
            fx.main_obj));
    Pe pe;
    pe_read(path_of("sub.exe"), &pe);
    if (r.status || !pe.ok || pe.subsystem != 2 || pe.stack_reserve != 4194304)
        return no(name, "/SUBSYSTEM:WINDOWS,6.00 /STACK:4194304", r.err);
    return nullptr;
}

char *case_bad_subsystem(const char *name)
{
    Result r = vl("bad.exe", text_format("/SUBSYSTEM:NOPE '%s'", fx.main_obj));
    if (!r.status)
        return no(name, "an unknown subsystem links");
    return nullptr;
}

char *case_map(const char *name)
{
    Result r =
        vl("map.exe", text_format("/MAP:%s/m.map '%s'", fx.dir, fx.main_obj));
    if (r.status || !file_exists(path_of("m.map")))
        return no(name, "/MAP: writes no map", r.err);
    return nullptr;
}

char *case_undefined(const char *name)
{
    Result r = vl("u.exe", text_format("'%s'", fx.undef_obj));
    if (!r.status)
        return no(name, "an undefined symbol links");
    return nullptr;
}

char *case_force_unresolved(const char *name)
{
    Result r =
        vl("uf.exe", text_format("/FORCE:UNRESOLVED '%s'", fx.undef_obj));
    if (r.status || !strstr(r.err, "missing") ||
        !file_exists(path_of("uf.exe")))
        return no(name, "/FORCE:UNRESOLVED does not warn and link", r.err);
    return nullptr;
}

char *case_libpath(const char *name)
{
    Result r = vl("lp.exe", text_format("/LIBPATH:%s '%s' mylib.lib", fx.libs,
                                        fx.use_lib));
    if (r.status)
        return no(name,
                  "/LIBPATH does not find mylib.Lib as mylib.lib:", r.err);
    return nullptr;
}

char *case_drectve_defaultlib(const char *name)
{
    Result r =
        vl("dl.exe", text_format("/LIBPATH:%s '%s'", fx.libs, fx.dirlib));
    if (r.status)
        return no(name,
                  "a .drectve /DEFAULTLIB is not searched in /LIBPATH:", r.err);
    return nullptr;
}

char *case_defaultlib_option(const char *name)
{
    Result r = vl("dl2.exe", text_format("/LIBPATH:%s /DEFAULTLIB:mylib '%s'",
                                         fx.libs, fx.use_lib));
    if (r.status)
        return no(name, "/DEFAULTLIB: on the command line:", r.err);
    return nullptr;
}

char *case_nodefaultlib(const char *name)
{
    Result r = vl("nd.exe", text_format("/LIBPATH:%s /NODEFAULTLIB '%s'",
                                        fx.libs, fx.dirlib));
    if (!r.status || !strstr(r.err, "fromlib"))
        return no(name, "/NODEFAULTLIB keeps the .drectve default library",
                  r.err);
    return nullptr;
}

char *case_nodefaultlib_named(const char *name)
{
    Result r =
        vl("nd2.exe",
           text_format("/LIBPATH:%s /DEFAULTLIB:mylib /NODEFAULTLIB:mylib '%s'",
                       fx.libs, fx.use_lib));
    if (!r.status || !strstr(r.err, "fromlib"))
        return no(name, "/NODEFAULTLIB:mylib keeps /DEFAULTLIB:mylib", r.err);
    return nullptr;
}

char *case_libpath_after(const char *name)
{
    Result r = vl("late.exe", text_format("'%s' mylib.lib /LIBPATH:%s",
                                          fx.use_lib, fx.libs));
    if (r.status)
        return no(name, "/LIBPATH after the library it finds:", r.err);
    return nullptr;
}

char *case_lib_environment(const char *name)
{
    Result r = vl("env.exe", text_format("'%s'", fx.dirlib),
                  text_format("LIB='%s' ", fx.libs));
    if (r.status)
        return no(name,
                  "a .drectve default library is not searched in LIB:", r.err);
    return nullptr;
}

char *case_opt_ref(const char *name)
{
    Result a = vl("opt.exe", text_format("/OPT:NOREF,NOICF %s '%s'",
                                         same_options, fx.main_obj));
    Result b = vl("optref.exe",
                  text_format("/OPT:REF %s '%s'", same_options, fx.main_obj));
    Pe keep, drop;
    pe_read(path_of("opt.exe"), &keep);
    pe_read(path_of("optref.exe"), &drop);
    const char *marker = "\xaa\xbb\xcc\xdd\xee";
    if (a.status || b.status || !keep.ok || !drop.ok ||
        !contains(keep.bytes, keep.length, marker, 5) ||
        contains(drop.bytes, drop.length, marker, 5))
        return no(name, "/OPT:NOREF,NOICF must keep unreferenced sections and "
                        "/OPT:REF drop them");
    return nullptr;
}

char *case_fixed_no(const char *name)
{
    Result r = vl("fx.exe",
                  text_format("/FIXED:NO %s '%s'", same_options, fx.main_obj));
    Pe pe;
    pe_read(path_of("fx.exe"), &pe);
    if (r.status || !pe.ok || !(pe.dll_characteristics & dynamic_base))
        return no(name, "/FIXED:NO drops the relocations", r.err);
    return nullptr;
}

char *case_dash_options(const char *name)
{
    char *command = text_format(
        "%s -nologo -out:%s/dash.exe -dll -noentry '%s' >/dev/null 2>&1",
        fx.vlink, fx.dir, fx.main_obj);
    if (system(command) || !file_exists(path_of("dash.exe")))
        return no(name, "-nologo -dll in MSVC mode fails");
    return nullptr;
}

char *case_dll_no_export(const char *name)
{
    Result r = vl("noexp.dll", text_format("/DLL /NOENTRY '%s'", fx.main_obj));
    Pe pe;
    pe_read(path_of("noexp.dll"), &pe);
    if (r.status || !pe.ok || pe.export_size)
        return no(name, "/DLL without /EXPORT exports something", r.err);
    return nullptr;
}

char *case_dll_implib(const char *name)
{
    Result r =
        vl("dll.dll",
           text_format("/DLL /IMPLIB:%s/x.lib /NOENTRY /EXPORT:helper '%s'",
                       fx.dir, fx.main_obj));
    Pe pe;
    pe_read(path_of("dll.dll"), &pe);
    if (r.status || !file_exists(path_of("x.lib")) || !pe.ok ||
        !(pe.characteristics & file_dll) || !pe.export_size)
        return no(name, "/DLL /IMPLIB: /EXPORT:", r.err);
    return nullptr;
}

char *case_response_file(const char *name)
{
    FILE *f = fopen(path_of("a.rsp"), "w");
    if (!f)
        return no(name, "cannot write a.rsp");
    fprintf(f, "/SUBSYSTEM:CONSOLE\n/ENTRY:mainCRTStartup\n\"%s\"\n",
            fx.main_obj);
    fclose(f);
    Result r = vl("rsp.exe", text_format("@%s/a.rsp", fx.dir));
    if (r.status || !file_exists(path_of("rsp.exe")))
        return no(name, "@file.rsp", r.err);
    return nullptr;
}

char *case_machine(const char *name)
{
    Result r = vl("e.exe", text_format("/MACHINE:ARM64 '%s'", fx.main_obj));
    if (!r.status)
        return no(name, "/MACHINE:ARM64 is not refused");
    return nullptr;
}

char *corrupt_case(const char *name, const char *tag)
{
    size_t length = 0;
    char *good = file_text(fx.main_obj, &length);
    char *file = path_of(text_format("bad-%s.obj", tag));
    FILE *f = fopen(file, "wb");
    if (!f)
        return no(name, "cannot write", file);
    if (!strcmp(tag, "trunc"))
        fwrite(good, 1, length / 2, f);
    else if (!strcmp(tag, "junk"))
        for (int i = 0; i < 4; i++)
            for (int b = 0; b < 256; b++)
                fputc(b, f);
    fclose(f);
    Result r = vl(text_format("bad-%s.exe", tag), text_format("'%s'", file));
    if (r.status != 1 || !strstr(r.err, "vlink: error"))
        return text_format("%s: corrupt object (%s) is not an error: status %d",
                           name, tag, r.status);
    return nullptr;
}

char *case_missing_response_file(const char *name)
{
    Result r = vl("nofile.exe",
                  text_format("@%s/missing.rsp '%s'", fx.dir, fx.main_obj));
    if (!r.status)
        return no(name, "a missing response file links");
    return nullptr;
}

/* vtest build --msvc: two programs compiled and linked in one process, vlink through ld::ld_main; the second link
   reads LIB anew, not what the first one freed */
char *case_vtest_build(const char *name)
{
    FILE *f = fopen(path_of("vt.c"), "w");
    if (!f)
        return no(name, "cannot write vt.c");
    fputs("int mainCRTStartup(void){return 3;}\n", f);
    fclose(f);
    f = fopen(path_of("vt.txt"), "w");
    if (!f)
        return no(name, "cannot write vt.txt");
    fprintf(f,
            "vt\x1f%s\x1f--target=x86_64-pc-windows-msvc\x1f-"
            "ffreestanding\x1fvt.c\n"
            "vt2\x1f%s\x1f--target=x86_64-pc-windows-msvc\x1f-"
            "ffreestanding\x1fvt.c\n",
            fx.dir, fx.dir);
    fclose(f);
    char *command = text_format("LIB='%s' %s --internal build '%s/vt.txt' -d "
                                "'%s/vt-out' --msvc -j 1 >/dev/null 2>&1",
                                fx.dir, fx.vtest, fx.dir, fx.dir);
    int status = system(command);
    size_t n = 0;
    char *tsv = file_text(path_of("vt-out/build.tsv"), &n);
    Pe pe;
    pe_read(path_of("vt-out/vt.exe"), &pe);
    if (status || !tsv || strncmp(tsv, "vt\tbuilt", 8) ||
        !strstr(tsv, "\nvt2\tbuilt") || !pe.ok)
        return no(name, "vtest build --msvc: not a PE image", tsv);
    return nullptr;
}

char *case_links_plain(const char *)
{
    return links_with_both("plain", "");
}
char *case_links_stack(const char *)
{
    return links_with_both("stack", "/STACK:2097152,8192");
}
char *case_links_gc(const char *)
{
    return links_with_both("gc", "/OPT:REF /OPT:ICF");
}
char *case_links_merge(const char *name)
{
    return case_merge(name);
}
char *case_links_debug(const char *)
{
    return links_with_both("debug", "/DEBUG");
}
char *case_links_fixed(const char *)
{
    return links_with_both("fixed", "/FIXED /BASE:0x400000");
}
char *case_corrupt_trunc(const char *name)
{
    return corrupt_case(name, "trunc");
}
char *case_corrupt_junk(const char *name)
{
    return corrupt_case(name, "junk");
}
char *case_corrupt_empty(const char *name)
{
    return corrupt_case(name, "empty");
}

struct NamedCase {
    const char *name;
    char *(*run)(const char *name);
    bool needs_lld;
};

constexpr std::array<NamedCase, 30> named = {{
    {.name = "links-plain", .run = case_links_plain, .needs_lld = true},
    {.name = "links-stack", .run = case_links_stack, .needs_lld = true},
    {.name = "links-gc", .run = case_links_gc, .needs_lld = true},
    {.name = "merge", .run = case_links_merge, .needs_lld = true},
    {.name = "links-debug", .run = case_links_debug, .needs_lld = true},
    {.name = "links-fixed", .run = case_links_fixed, .needs_lld = true},
    {.name = "subsystem-windows-stack",
     .run = case_subsystem,
     .needs_lld = false},
    {.name = "unknown-subsystem",
     .run = case_bad_subsystem,
     .needs_lld = false},
    {.name = "map", .run = case_map, .needs_lld = false},
    {.name = "undefined-symbol", .run = case_undefined, .needs_lld = false},
    {.name = "force-unresolved",
     .run = case_force_unresolved,
     .needs_lld = false},
    {.name = "libpath-finds-library", .run = case_libpath, .needs_lld = false},
    {.name = "drectve-defaultlib",
     .run = case_drectve_defaultlib,
     .needs_lld = false},
    {.name = "defaultlib-option",
     .run = case_defaultlib_option,
     .needs_lld = false},
    {.name = "nodefaultlib", .run = case_nodefaultlib, .needs_lld = false},
    {.name = "nodefaultlib-named",
     .run = case_nodefaultlib_named,
     .needs_lld = false},
    {.name = "libpath-after-library",
     .run = case_libpath_after,
     .needs_lld = false},
    {.name = "lib-environment",
     .run = case_lib_environment,
     .needs_lld = false},
    {.name = "opt-ref", .run = case_opt_ref, .needs_lld = false},
    {.name = "fixed-no", .run = case_fixed_no, .needs_lld = false},
    {.name = "dash-options", .run = case_dash_options, .needs_lld = false},
    {.name = "dll-no-export", .run = case_dll_no_export, .needs_lld = false},
    {.name = "dll-implib-export", .run = case_dll_implib, .needs_lld = false},
    {.name = "response-file", .run = case_response_file, .needs_lld = false},
    {.name = "machine-arm64-refused", .run = case_machine, .needs_lld = false},
    {.name = "corrupt-truncated",
     .run = case_corrupt_trunc,
     .needs_lld = false},
    {.name = "corrupt-junk", .run = case_corrupt_junk, .needs_lld = false},
    {.name = "corrupt-empty", .run = case_corrupt_empty, .needs_lld = false},
    {.name = "missing-response-file",
     .run = case_missing_response_file,
     .needs_lld = false},
    {.name = "vtest-build-msvc", .run = case_vtest_build, .needs_lld = false},
}};

char *judge_cmdline(void *, const Instance &instance)
{
    instance.get(workspace);
    const char *name = instance.test;
    for (const NamedCase &c : named)
        if (!strcmp(c.name, name))
            return c.run(name);
    return text_format("%s: no such case", name);
}

/* an object assembled by clang for the MSVC target, or null */
char *assemble(const char *name, const char *text)
{
    char *source = path_of(text_format("%s.s", name));
    char *object = path_of(name);
    FILE *f = fopen(source, "w");
    if (!f)
        return nullptr;
    fputs(text, f);
    fclose(f);
    char *clang = tool_path("clang");
    char *command =
        text_format("'%s' -target x86_64-pc-windows-msvc -c '%s' -o '%s' 2>&1",
                    clang, source, object);
    if (system(command))
        return nullptr;
    return object;
}

const char *workspace_up(FixtureFrame &, Fixture &)
{
    char *ar = tool_path("llvm-ar");
    fx.lld_link = tool_path("lld-link");
    std::array<char, 4096> self{};
    ssize_t n = port::process_executable(self.data(), self.size());
    if (n <= 0)
        return "cannot find this vtest";
    char *slash = strrchr(self.data(), '/');
    *slash = 0;
    fx.vlink = text_format("%s/vlink", self.data());
    fx.vtest = text_format("%s/vtest", self.data());
    fx.dir = text_format("%s/vlink-msvc-cmdline", suite_options.out_directory);
    if (!port::tree_remove(fx.dir) ||
        !port::tree_make(text_format("%s/libs", fx.dir)))
        return "cannot make the work directory";
    fx.libs = text_format("%s/libs", fx.dir);
    fx.main_obj = assemble(
        "main.obj",
        ".text\n.globl mainCRTStartup\nmainCRTStartup: call helper\n xorl "
        "%eax,%eax\n retq\n"
        ".globl helper\nhelper: retq\n"
        ".section .rtc$A,\"dr\"\n.byte 1,2,3,4\n"
        ".section .text$unused,\"xr\",discard,unusedfn\n.globl unusedfn\n"
        "unusedfn: .byte 0xaa,0xbb,0xcc,0xdd,0xee\n");
    fx.undef_obj = assemble(
        "undef.obj",
        ".text\n.globl mainCRTStartup\nmainCRTStartup: call missing\n retq\n");
    char *lib_source =
        assemble("lib1.obj", ".text\n.globl fromlib\nfromlib: retq\n");
    fx.use_lib = assemble(
        "uselib.obj",
        ".text\n.globl mainCRTStartup\nmainCRTStartup: call fromlib\n retq\n");
    fx.dirlib = assemble(
        "dirlib.obj",
        ".text\n.globl mainCRTStartup\nmainCRTStartup: call fromlib\n retq\n"
        ".section .drectve,\"yn\"\n.ascii \" /DEFAULTLIB:mylib.lib\"\n");
    if (!fx.main_obj || !fx.undef_obj || !lib_source || !fx.use_lib ||
        !fx.dirlib ||
        system(text_format("'%s' crs '%s/mylib.Lib' '%s'", ar, fx.libs,
                           lib_source))) {
        return "clang could not assemble the objects";
    }
    return nullptr;
}

int run_cmdline(const Host &, const Options &o)
{
    suite_options = o;
    Collector collector;
    workspace = collector.fixtures().add<Fixture, workspace_up>("workspace",
                                                                FixtureSuite);
    if (!tool_path("clang") || !tool_path("llvm-ar")) {
        collector.drop("all: needs clang and llvm-ar");
        return collector_run("vlink-msvc-cmdline", collector, judge_cmdline,
                             nullptr, o, false);
    }
    bool have_lld = tool_path("lld-link") != nullptr;
    for (const NamedCase &c : named) {
        if (c.needs_lld && !have_lld)
            collector.drop(text_format("%s: needs lld-link", c.name));
        else
            collector.test(c.name).uses({workspace});
    }
    return collector_run("vlink-msvc-cmdline", collector, judge_cmdline,
                         nullptr, o, false);
}

Suite cmdline_suite = {.name = "vlink-msvc-cmdline",
                       .covers = "src/ld",
                       .about = "vlink in link.exe mode: options and their "
                                "effect on small MSVC-target objects",
                       .run = run_cmdline};
SuiteRegistration cmdline_registration(&cmdline_suite);

} // namespace

} // namespace vtest_suite
