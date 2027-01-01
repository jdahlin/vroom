/*
 * vtest suite: collection apart from execution.
 *
 *   vtest SUITE --collect-only [options]   the cases this host can run, one per line (--why: the dropped ones)
 *   vtest SUITE [options]     collect, build (vtest build), run in shards (vtest run --shard),
 *                                   judge against the expectation files, report, exit 1 on a failure
 *
 * A suite names where its tests are and how each is built; the host probe
 * (CPU, OS, tools, runtime files) drops a case the host cannot run before
 * anything is compiled.  Expectations are files next to the test (expect.cpp).
 */
#ifndef VCC_BIN_VTEST_SUITE_H
#define VCC_BIN_VTEST_SUITE_H

#include "common/cmdlib.h"
#include <array>
#include <stddef.h>
#include "common/attributes.h"
#include "common/buffer.h"
#include "common/vector.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

/* the options of a suite process, `vtest --help`'s list: one table (cli.cpp) for parsing, operands and the help */
enum class Opt {
    ProgressFile = 1,
    Jobs,
    Cores,
    Node,
    Markers,
    Keyword,
    Level,
    Vflags,
    CaseTimeout,
    Timeout,
    OutDir,
    Record,
    Junit,
    CpuMask,
    CpuClaim,
    Break,
    Pie,
    Pic,
    Why,
    Bless,
    MsvcRoot,
    Target,
    Linker,
    Qemu,
    QemuSysroot,
    Keep,
    Full,
    Isolate,
    Progress,
    Verbose,
    Compiler,
    Program,
    Set,
    Coverage,
    Replay,
    Order,
    Quiet,
    StopFirst,
    Report,
    NoCapture,
    Durations,
    MaxFail,
    Failed,
    Inventory
};
const common::CmdlibOption *option_table();

/* what the host can run: answered once, at collection */
struct Host {
    const char *cpu; /* "x86_64", "aarch64"; "wasm32", "wasm64" (--target) */
    const char
        *os; /* "linux", "darwin"; "emscripten" (--target wasm32|wasm64) */
    const char *headers; /* VCC_INCDIR: vcc's own headers */
    /* the C runtime files programs are linked with (x86-64 Linux, glibc); null when absent */
    char *crt1, *crti, *crtn, *crtbegin, *crtend, *libc_nonshared;
    char *libgcc, *libgcc_s, *libm, *libc, *libatomic;
    char *crtbegin_t, *libgcc_eh,
        *libc_a;     /* a static link: crtbeginT.o, libgcc_eh.a, libc.a */
    char *libstdcxx; /* the C++ runtime (libstdc++.so.6): null when absent */
    char *scrt1, *crtbegin_s,
        *crtend_s; /* the position-independent variants (null when absent) */
    char *
        intrinsics_include; /* a directory with <immintrin.h> (a system's, not run); null when absent */
    const char *source_root; /* the checkout: src/test is below it */
    const char *
        triple; /* the Linux target of the code generation tests: "x86_64-linux-gnu", "aarch64-linux-gnu" */
    const char *
        native_triple; /* the target of programs that run here: triple, or "x86_64-pc-windows-msvc" on Windows */
    const char *dynamic_linker; /* the program interpreter the images name */
    const char *loader_file; /* ... where it is here, for a link against it */
    char *
        qemu; /* --qemu: qemu-aarch64 that runs the images of an arm64 target on another CPU, else null */
    char *sysroot;        /* its -L: the cross C library */
    char *arch_include;   /* arm64: the glibc headers of the target's own */
    char *system_include; /* arm64: and the common ones */
    const char *wine;     /* runs the Windows images (--msvc-root), else null */
    /* --target wasm32|wasm64 (doc/PLAN-wasm.md W3): emscripten's standalone modules, run by node through
       src/test/rt/wasm-run.mjs; what `src/scripts/fetch-testsuites.sh emscripten node` puts in work/ */
    int wasm_bits; /* 32 or 64; 0: not a wasm target */
    char *node;    /* work/node/bin/node (one that runs memory64), else null */
    char *wasm_launcher; /* src/test/rt/wasm-run.mjs */
    char *wasm_sysroot; /* work/emscripten/emscripten/cache/sysroot: include/ */
    char *
        wasm_lib; /* its lib/wasm32-emscripten or lib/wasm64-emscripten: crt1.o and the archives; null when not built */
    char *
        wasm_pthread_layout; /* "STACK,SIZE": where struct pthread keeps its stack (the launcher starts threads) */
};
/* the wasm part of the probe (wasm-target.cpp) */
void host_probe_wasm(Host *h, const char *target);
/* the linker's inputs of a wasm program, in order after the program's objects: the C library of the sysroot
   (threads: the variants built with -pthread; cxx: libc++abi and libunwind with wasm exceptions first) */
void wasm_link_libraries(const Host &h, bool threads, bool cxx,
                         common::vector<char *> *out);
/* its options and start-up objects, before the program's objects */
void wasm_link_prefix(const Host &h, bool threads, common::vector<char *> *out);
/* run the modules of MANIFEST (wasm-run.mjs's format) in one node process; the launcher's exit status */
int wasm_launcher_run(const char *node, const char *launcher, int bits,
                      const char *pthread_layout, const char *manifest,
                      const char *results);

bool file_exists(const char *path);
bool tool_exists(const char *name);
/* NAME in the directory of this program */
char *tool_beside(const char *name);
char *tool_path(
    const char *
        name); /* LLVM's tool NAME (newest /usr/lib/llvm-N/bin, else PATH) or null */
char *
command_output(const char *command); /* standard output of a shell command */
/* what is left of a stream, a NUL after it, its size in *length (may be null) */
char *stream_text(FILE *f, size_t *length = nullptr);
void host_probe(Host *h, const char *argv0, const char *msvc_root,
                const char *target = nullptr,
                const char *qemu_sysroot = nullptr);
extern const char *
    expect_arch; /* the target's CPU where its expectations may differ from x86-64's (NAME.aarch64.expect,
                    NAME.wasm32.expect, NAME.wasm64.expect): "aarch64", "wasm32", "wasm64"; null on x86-64 */
extern const char
    *expect_os; /* "darwin" on macOS (NAME.darwin.expect), "windows" on
                                 Windows */
/* the C runtime files of this host's target (x86-64 or arm64) */
/* the exit status of a suite that ran no case, for want of its input or because none was selected (pytest's) */
inline constexpr int exit_nothing_run = 5;
/* what the exit status of a suite's process and the last line of its log say of it */
enum class SuiteOutcome : uint8_t { Passed, Failed, Skipped };
SuiteOutcome suite_outcome(int status, const char *last_line);
bool host_has_native_runtime(const Host &h);
/* a C program built for this host runs here: Linux with its C runtime files, or Windows with LIB set */
bool host_runs_native_c(const Host &h);
/* ... of an x86-64 host (the x86 suites) */
bool host_has_runtime(const Host &h);

/* the expectation of a case: exit status and standard output (expect.cpp) */
struct Expectation {
    int exit_code = 0;
    char *output = nullptr; /* malloc'ed; empty when no file */
    size_t length = 0;
    bool file = false; /* there is a file next to the test */
};
/* plain_ok: a file without the header line is plain standard output with exit 0 (tcc's own) */
void expectation_read(const char *path, Expectation *e, bool plain_ok = false);
/* where this host writes the expectation read from PATH: NAME.darwin.expect,
   NAME.aarch64.expect or PATH */
char *expectation_own_path(char *path);
bool expectation_write(const char *path, int exit_code, const char *out,
                       size_t length);

/* one argument list per source: flags and the source file, compiled apart and linked together */
struct Compile {
    char **argv = nullptr;
    int argc = 0;
};

/* what a snapshot probe records of one compile */
enum class ProbeFormat {
    Stderr,               /* the diagnostics */
    TokensAndDiagnostics, /* standard output as one token a line, then each `FILE:L:C: warning|error: text` line of stderr */
    Tokens, /* standard output, line continuations joined, as one token a line */
    DiagnosticLines, /* only the `FILE:L:C: error|warning|note: text` lines of stderr: not the include stack or the source lines */
    ElfData, /* snapshot-elf.cpp: the bytes of each data symbol (Probe::mask_x87_padding) */
    ElfSummary, /* snapshot-elf.cpp: GOT and TLS relocations and the symbols of the object */
    ObjectSections, /* snapshot-elf.cpp: the section and write permission of each data symbol */
    Assembled, /* the object Probe::output_file as `sha256 HEX SIZE`; when the job fails, the FILE:LINE of each error and note */
    OutputFile, /* the file Probe::output_file the job wrote */
    Rendered,   /* Probe::render's text from the case's files */
    Refusal, /* the diagnostics of a compile that must fail with status 1, vcc's source line numbers as N */
    Stdout, /* standard output of a compile that succeeds without a word on stderr */
    RefusalDump, /* standard output (a dump of the refusals), vcc's source line numbers as N */
    Report /* standard output, then `exit N` when not 0, then `stderr:` and the diagnostics */
};
/* checks on a probe's diagnostics, besides the snapshot (bits of Probe::checks) */
constexpr unsigned check_every_diagnostic_has_id =
    1; /* -fdiagnostics-show-id: each one ends in [id] */
constexpr unsigned check_exit_matches_errors =
    2; /* non-zero exactly when an error is reported */
constexpr unsigned check_fix_converges =
    4; /* --fix repeated on a copy gives the snapshot file, and stops changing it */
constexpr unsigned check_refused =
    8; /* fails and stderr has Probe::error_contains */
constexpr unsigned check_same_as_alternative =
    64; /* Probe::alternative gives the same status, diagnostics and object (@OBJECT@, @ALT_OBJECT@) */
constexpr unsigned check_links_or_errors =
    128; /* succeeds, or fails with an \"error:\" line (a linker's: no crash) */
constexpr unsigned check_no_output = 32; /* nothing on standard output */
constexpr unsigned check_silent = 16; /* succeeds and writes nothing at all */
/* one compile of a snapshot suite, run in this process (vxx::words_run), its text compared with a file */
struct Probe {
    Compile compile;
    Compile alternative; /* check_same_as_alternative */
    common::vector<char *>
        environment; /* NAME=VALUE: the job's, not this process's */
    char *expect_path = nullptr;
    bool skip_if_fails =
        false; /* the case is dropped (not a failure) when this compile fails: the file does not build with this suite's flags */
    /* after the other checks: base is RUNDIR/ID, the case's files are base.obj, base.alt.obj, base.third.obj and base.s
       (@OBJECT@, @ALT_OBJECT@, @THIRD_OBJECT@, @ASSEMBLY@); false with *detail set fails it */
    bool (*verify)(const char *base, const char *argument,
                   char **detail) = nullptr; /* argument: render_argument */
    bool verify_reads_streams =
        false; /* true when verify reads ID.pK.{out,err,status} on disk */
    char *(*render)(const char *base, const char *argument) =
        nullptr; /* ProbeFormat::Rendered: the text compared with the expectation (base as for verify) */
    char *render_argument = nullptr; /* its second argument */
    bool link =
        false; /* compile.argv is vlink's command line, run in process (ld::ld_main) in the case's directory */
    bool compare_as_elf =
        false; /* check_same_as_alternative: equal as elf_canonical_text says (labels renumbered) */
    bool mask_x87_padding =
        false; /* ElfData: zero the padding of an x87 long double array */
    char *copy_directory =
        nullptr; /* the job runs in a copy of this directory (LINKS: `NEW EXISTING` hard links) */
    char *section =
        nullptr; /* a heading: probes of a case sharing one expectation file add a `## section` each */
    char *output_file =
        nullptr; /* ProbeFormat::OutputFile: relative to the job's directory */
    ProbeFormat format = ProbeFormat::Stderr;
    unsigned checks = 0;
    char *error_contains = nullptr;
};

struct Case {
    common::vector<Probe>
        probes;           /* snapshot suites: these instead of sources */
    char *id = nullptr;   /* names the files in the output directory: no '/' */
    char *name = nullptr; /* what a person calls it: suite/NAME */
    char *cwd = nullptr;
    char *path = nullptr;        /* the main source */
    char *expect_path = nullptr; /* where its expectation is (or would be) */
    common::vector<Compile> sources;
    char *symbols_path =
        nullptr; /* NAME.symbols: what the main object must define (symbols.cpp); null: not checked */
    char *xfail = nullptr; /* a known failure: its issue */
    char *xfail_stage =
        nullptr; /* `xfail@STAGE` in the skip table: only a failure at that stage is expected (null: any but a signal, a timeout and a lost run) */
    int timeout_milliseconds = 0; /* 0: the run's; also the compile's limit */
    enum class Build { Run, LinkOnly, CompileOnly } build = Build::Run;
    bool output_free = false; /* only the exit status is checked */
    bool needs_process =
        false; /* `vcc-require: program=process`: linked for the system's loader, run in a process of its own */
    char *stdin_text = nullptr;  /* what the program reads on standard input */
    common::vector<char *> args; /* its arguments after argv[0] */
    Expectation expect;
};

/* every symbol name of an object's symbol table (defined or not), one per line with a '\n' before the first; null when unreadable */
char *object_all_names(const char *path);

/* the defined symbols of an object as the text of a .symbols file (symbols.cpp); malloc'ed, null with *why */
char *elf_canonical_text(const char *path);
char *elf_section_digest(
    const char *path,
    const char
        *section); /* SHA-256 of a section's bytes as hex, null when absent */
char *elf_data_text(const char *path, bool x87_padding_masked);
/* object-check.cpp: an ELF64 object checked in this process (no llvm-dwarfdump, no llvm-nm); false with *detail */
bool dwarf_object_check(const char *path, char **detail);
/* when set (a thread's own), called with a key for each DWARF feature the checked object uses: a DIE's tag, each
   attribute with its form, each line-program opcode (the suites choose the sources that cover every feature) */
extern thread_local void (*dwarf_feature_hook)(uint64_t key);
bool cfi_object_check(const char *path, char **detail);
char *elf_summary_text(const char *path, bool sections_only);
char *object_symbols_text(const char *path, const char **why);

struct Dropped {
    char *name;
    const char *why;
};

struct Options {
    const char *out_directory = nullptr;
    const char *pic =
        "-fno-PIE";            /* --pie, --pic: the code model of vcc's side */
    const char *level = "-O2"; /* vcc's level; a test's own -O flag wins */
    const char *edition =
        nullptr; /* "20": of a case, for the `when=std:20` of its directives */
    common::vector<char *> vflags; /* more flags for vcc alone */
    common::vector<char *>
        nodes; /* --node ID: exact ids (pytest's path::id); none: all */
    char *markers = nullptr;        /* the one -m expression; null: all */
    common::vector<char *> filters; /* the one -k expression; none: all */
    int jobs = 0;
    int timeout_milliseconds = 20000;
    int case_deadline_milliseconds =
        -1; /* --case-timeout overrides the test marker, 0 disables */
    bool why = false, list = false, bless = false, keep = false, quiet = false;
    const char *inventory =
        nullptr; /* --inventory DIR: sema's refusals (sema-inventory.h) */
    const char *junit = nullptr;
    const char *record =
        nullptr; /* --record DIR: the run archive, DIR/run.jsonl (run-record.h) */
    /* --msvc-root: on x86-64 Linux, build for the Windows target against this msvc-wine install, run by Wine */
    const char *msvc_root = nullptr;
    /* --target wasm32|wasm64: build for wasm32|wasm64-unknown-emscripten, run by node (null: this host's target) */
    const char *target = nullptr;
    /* --qemu: on another CPU, build for arm64 Linux and run by qemu-aarch64 against this sysroot (--qemu-sysroot) */
    const char *qemu_sysroot = nullptr;
    /* --linker PROG: PROG links the programs with vlink's command line (ld.lld, wasm-ld), not vlink in process */
    const char *linker = nullptr;
    const char *report = nullptr; /* -r LETTERS: the short summary */
    int durations =
        -1; /* --durations N: the N slowest cases (0: all); -1: none */
    int max_failures =
        0; /* --maxfail N (-x is 1): stop judging after N failures */
    bool first =
        false; /* -x: report the first failure only (and stop judging after it where cases are judged one by one) */
    bool failed_only =
        false; /* --failed: only the cases that failed in the last run of this suite and level */
    common::vector<char *>
        failed_names;                  /* those cases, read from failed_file */
    const char *failed_file = nullptr; /* build/vtest-failed/SUITE-LEVEL.txt */
    const char *build_directory =
        nullptr; /* where vtest and vxx are (the directory of argv[0]) */
    bool full =
        false; /* --full: every source of a suite that runs a coverage-minimal corpus */
    const char *compiler =
        "auto"; /* --compiler auto|inprocess|process: compile in a reusable worker, or give every case a fresh process (a build process each; a check case judged in a forked worker of its own) */
    const char *program =
        "auto"; /* --program auto|inprocess|process: where a built program runs (a reusable shard of this tool's loader, or a fresh OS process); a forced inprocess never falls back */
    bool isolate =
        false; /* --isolate: each case in a process of its own, where a suite can run them in this one */
    const char *cpu_mask =
        nullptr; /* --cpu-mask F,G: pretend these CPU features are absent (host-cpu.h) */
    const char *cpu_claim =
        nullptr; /* --cpu-claim F,G: pretend they are present */
    const char *break_how =
        nullptr; /* --break trap|hang: x86-intrinsics' programs fault or spin first (the watchdog's test) */
    const char *coverage =
        nullptr; /* --coverage FILE (with -j 1): write the corpus list again, as the suite's .inc text */
    enum class Order { Auto, Canonical, Lpt, Seed } order = Order::Auto;
    uint64_t seed = 0; /* --order seed:N */
    const char *replay =
        nullptr; /* --replay FILE: run only the cases in FILE, in that exact order */
};

class Collector;
struct Collected {
    common::vector<Case> cases;
    common::vector<Dropped> dropped;
    /* the same declarations as tests of a Collector (collector.h): case_add and case_drop make them, so that a duplicate
       name is a collection error where it is declared and `--collect-only` lists what the run would */
    Collector *tests = nullptr;
};

/* a suite: where its tests are, how each is built */
struct Suite {
    const char *name = nullptr;
    /* the directories its tests are in and the implementation they cover, separated by spaces: `vtest PATH` selects it */
    const char *covers = "";
    const char *about = nullptr;
    void (*collect)(const Host &, const Options &, Collected *) = nullptr;
    bool snapshot =
        false; /* its cases are probes (snapshot.cpp): no build, no run */
    bool native_c =
        false; /* builds C programs for this host and links them against its C runtime */
    bool link_atomic = false; /* also links libatomic (wide atomics call it) */
    /* a check suite (check.h): judges its cases itself, nothing is built; o.list: only list them */
    int (*run)(const Host &, const Options &) = nullptr;
    bool probe =
        false; /* a child of another suite's test (s1-acceptance): `vtest` leaves it out */
    /* why every case fails on macOS (an issue), where the suite compares against Linux's output */
    const char *darwin_gap = nullptr;
    Suite *next = nullptr;
};

/* a suite file defines `static Suite s = {...}; static SuiteRegistration r(&s);`: no shared table to edit */
struct SuiteRegistration {
    explicit SuiteRegistration(Suite *suite);
};
Suite *suite_first();

char *text_dup(const char *s);
/* a T copied out of bytes at an offset: no pointer into the bytes is cast to T * (they need not be aligned) */
template <class T> T load_at(const char *bytes, size_t offset)
{
    T value{};
    memcpy(&value, bytes + offset, sizeof value);
    return value;
}
/* the text for a condition: both operands are evaluated, so they are literals or plain variables */
inline const char *choose_text(bool condition, const char *when_true,
                               const char *when_false)
{
    if (condition)
        return when_true;
    return when_false;
}

VFORMAT(1, 2) char *text_format(const char *format, ...);
/* DIR/work of the running suite's output directory (-d DIR), absolute: for its files.  Two runs of a suite at once have
   a directory each. */
char *suite_work_directory();
/* the word in single quotes for a shell */
char *shell_quote(const char *w);
/* this program's file (malloc'ed), or null */
char *own_executable();
char *file_text(
    const char *path,
    size_t *length); /* malloc'ed, NUL after the end; null if unreadable */
void case_drop(Collected *c, const char *name, const char *why);
/* whether -k and --failed select a case */
bool case_selected(const Options &o, const char *name);
/* -k EXPRESSION (pytest's: and, or, not, parentheses, case-insensitive substrings of the id) */
const char *select_error(const char *expression);
/* -m EXPRESSION: the same grammar over markers, a word being a marker (a `//% tags` word) of the case, exactly */
const char *marker_error(const char *expression);
void case_tag_add(
    const char *test,
    const char *tag); /* the cases of TEST (and TEST[rows]) carry TAG */
bool select_matches(const char *expression, const char *name);
/* remember the failures of this run for --failed: SELECTED are the cases this run covered, FAILED those that failed;
   the failures of cases it did not cover stay */
/* the verdict of one case: "pass", "fail", "xfail" or "xpass".  A case with no result (its shard ended early:
   `infrastructure`) is a failure whatever its expectation says: a declared failure cannot cover a lost run. */
const char *outcome_kind(bool passed, bool xfail, bool infrastructure);
/* does a marker declared for DECLARED (null: any stage) cover a failure at STAGE?  A crash, a timeout or a lost run
   is covered only by a marker that names that stage. */
bool xfail_covers(const char *declared, const char *stage);
/* the stage an xfail directive names after its item, `ITEM, signal: signal 4`,
   where that is one an xfail without a stage does not cover; else null */
const char *xfail_stage_named(const char *bug);

void failures_record(const Options &o, const common::vector<char *> &selected,
                     const common::vector<char *> &failed);
Case &case_add(Collected *c, const char *suite, const char *name,
               const char *path, const Options &o, bool plain_ok = false,
               bool read_expect = true);
void compile_add(Case *c, const char *const *argv, int argc);

/* whether the file `path` holds `got`, which --bless makes it; where not, *detail says so */
bool snapshot_compare(const Options &o, const char *path, const char *got,
                      char **detail);
/* run a snapshot suite's probes in this process on the pool and judge them */
int snapshot_run(const Suite &suite, const Options &o,
                 common::vector<Case> &cases, int dropped, double started);
Probe &probe_add(Case *c, const char *const *argv, int argc,
                 const char *expect_path);

int suite_main(int argc, char **argv);
int all_main(int argc, char **argv);
/* vtest --snapshot eh-lsda (suite-eh-lsda.cpp): src/test/eh/cxx_NAME.lsda from clang++ */
int eh_lsda_snapshot(const char *root);

} // namespace vtest_suite

#endif
