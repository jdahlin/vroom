/*
 * The vbuild-boundary suite: compiles that vbuild runs as children of one server, forked at the boundary after
 * their -include files (src/bin/vbuild/boundary-server.cpp, doc/PLAN-header-sharing.md HS3), give what each
 * command gives alone.  A build is a manifest of compiles that differ in their file names only; every compile is
 * also run here, in this process, without a boundary, and vbuild's build must agree with it: the object and the
 * depfile byte for byte, no object where the compile fails, and the lines the build printed are the lines the
 * compiles printed.  vbuild's report (-d report=) says how each compile went, which a test states:
 *
 *   shared      the child's result was taken
 *   missed      the child said its result is not the compile's, which then ran alone
 *   failed      the child failed, and the compile alone, whose diagnostics the build shows, fails too
 *   no-server   the server did not get to a child for it (its -include files do not compile to a boundary, or
 *               changed), and it ran alone
 *
 * The builds:
 *   cxx-run     the tests of src/test/cxx/run, grouped by their #include lines (the group's file P), groups of
 *               two or more, at -j 1 and -j 6.  A test is shared unless it says `cxx-boundary: missed` or
 *               `vbuild-boundary: no-server`.
 *   warn        src/test/vbuild/boundary/warn-*.cpp with warn.h: warnings of the header and of a file, an error,
 *               a miss (each file's first comment word is its result)
 *   dated       dated-*.cpp with dated.h, which expands __DATE__: no child
 *   added       added-*.cpp, whose commands name no -include file: the build gives them added.h
 *               (vbuild_prefix), and the compile to agree with is the command's, without it (HS4).  A unit that
 *               has of added.h just what it includes is shared; one that depends on a file of it that it does
 *               not include, includes one otherwise than at file scope with the macros the file was read
 *               with, or prints, is missed
 *   emitted     emitted-*.cpp with emitted.h, a part of which has every unit that includes it emit an object
 *   ordered     ordered-*.cpp with ordered.h, whose files are in another order than the units have them, and
 *               declare what another defines
 *   leaning     leaning-*.cpp with leaning.h, whose files use what others of it declare and do not include them
 *   altered     altered-*.cpp with altered.h, whose files redeclare, hide or bring in what altered-base.h, the
 *               one file each unit includes, has
 *   completed   completed-*.cpp with completed.h, their commands' own: a unit that defines a class the
 *               definitions made for completed.h found undefined is missed
 *   started     started-*.cpp with started.h: the same of objects with an initialization
 *   chosen      chosen-*.cpp, with no file named anywhere: vbuild chooses the group's, the headers, the library's
 *               (src/test/vbuild/boundary-library, found by -I, in a case by -isystem) and the sources' own, that two of the sources
 *               include, without one that does not compile by itself (HS5)
 *   defined     defined-*.cpp with defined.h, whose commands differ in their -D options (`boundary-flags:`): a
 *               macro that no file the unit includes reads leaves it shared
 *   changed     changed-*.cpp with changed.h, which includes a file that the build writes again between the
 *               `before` compiles and the `after` ones: the server ends, the after compiles run alone or with
 *               another server
 *   rewritten   the same compiles, whose header is vbuild's own
 *   appearing   appearing-*.cpp with appearing.h, which asks __has_include of that file: there is none until the
 *               build writes it
 *   linked      the same, with a symbolic link that leads to no file until then
 *   quoted      quoted-*.cpp with quoted.h, whose commands name a target of the depfile by -MQ too
 *   discarded   the same with -MF /dev/null, of which --verify-shared compares nothing
 *   named       named-*.cpp with named.h, which has using-declarations of functions that are named and not
 *               called, and a typedef that two files declare once, one of them in a namespace
 *   instantiated  instantiated-*.cpp with instantiated.h, a file of which instantiates a template explicitly
 *   within      within-*.cpp with within.h: what is in effect around an #include (pragmas, macros pushed, braces,
 *               a declaration begun, a system header) is in the unit what it was where the file was read, or the
 *               unit is missed
 *   diagnosed   with a file that leaves a #pragma diagnostic in effect: a unit has it where it includes the file
 *   packed, weakened, rounded, unbalanced, counted   with a file that leaves a #pragma in effect,
 *               for the next file or for the whole unit, or has a __COUNTER__: nothing is shared
 *   renamed     renamed-*.cpp with renamed.h, whose headers define macros that the text of others of them names
 *   language    language-*.cpp compiled as C: nothing is shared, each is its own object
 *   time-limit, killed-child, killed-server, stopped-child, stopped-server   slow-*.cpp with slow.h:
 *               --shared-time-limit=1 or a command of the build ends a compile, or the server, or stops it, and the build is still the compiles alone
 *   differs     differs-*.cpp with differs.h, one of which has __TIME__: --verify-shared fails the build
 *   case-NAME   cases/NAME.txt, a build in one file (case_units): all.h, a.h, b.h, c.h and the units, in which
 *               something is looked for before, or after, what another file or the unit has of it; own.h, if there
 *               is one, is the commands' own -include file ("shared-own": the unit shares that and not all.h).
 *               Without all.h vbuild chooses the headers, and `chosen` is the text of the file it is to write
 * A build is run at -j 1, and at -j 6 with --verify-shared, which leaves the output of the compile alone in place:
 * the first run is the one that compares what a child wrote.
 */
#include "check.h"
#include "check-internal.h"
#include "collect.h"
#include "collector.h"
#include "../v++/in-process.h"
#include "port/fd.h"
#include "port/tree.h"
#include <algorithm>
#include <array>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

namespace vtest_suite
{

namespace
{

struct VbuildSuite {
    const Host *host = nullptr;
    const Options *options = nullptr;
    char *run_tests = nullptr; /* src/test/cxx/run */
    char *fixtures = nullptr;  /* src/test/vbuild/boundary */
    char *scratch = nullptr;
    char *vbuild = nullptr;
};
VbuildSuite suite;

/* one compile of a build */
struct Unit {
    char *source = nullptr;       /* absolute */
    char *name = nullptr;         /* of its files in the scratch directory */
    char *prefix = nullptr;       /* the file of -include */
    char *expect = nullptr;       /* its row in the report; "failed": none */
    common::vector<char *> flags; /* its own (`boundary-flags:`) */
    bool after = false; /* changed: compiled after the header is rewritten */
    /* the compile alone */
    int status = 0;
    char *diagnostics = nullptr;
    char *object = nullptr;
    size_t object_length = 0;
    char *depfile = nullptr;
};

struct Build {
    const char *tag = nullptr;
    common::vector<Unit> units;
    bool quiet = false;  /* -w */
    bool added = false;  /* the -include file is vbuild's, not the command's */
    bool chosen = false; /* ... and vbuild chooses it */
    char *choice = nullptr; /* ... which is to be this text */
    bool changed = false;   /* the build rewrites changed-generated.h */
    bool appearing = false; /* ... and there is none before */
    bool linked = false;    /* ... but a symbolic link to where it is made */
    char *own = nullptr;    /* the command's own -include file, before it */
    char *own_pch =
        nullptr;            /* ... and that file precompiled, as CMake has it */
    bool quoted = false;    /* -MQ beside -MT */
    bool discarded = false; /* -MF /dev/null */
    bool restored =
        false; /* changed: the file, or appearing: its directory, gets its time back */
    bool oversized = false; /* the last unit has a macro of 67,000 characters */
    enum class Disturbed {
        No,
        TimeLimit,   /* --shared-time-limit=1 */
        KilledChild, /* a command of the build kills one */
        KilledServer,
        StoppedChild, /* ... stops one, which then does nothing */
        StoppedServer,
        Differs, /* --verify-shared is to fail */
    };
    Disturbed disturbed = Disturbed::No;
    char *directory = nullptr;
    char *headers = nullptr; /* where the -include file's own are */
};

bool stops(const Build &build)
{
    return build.disturbed == Build::Disturbed::StoppedChild ||
           build.disturbed == Build::Disturbed::StoppedServer;
}

bool kills(const Build &build)
{
    return build.disturbed == Build::Disturbed::KilledChild ||
           build.disturbed == Build::Disturbed::KilledServer || stops(build);
}

/* a line of vbuild's own: progress, a failed edge, its last words */
bool starts_with(const char *line, const char *prefix)
{
    return !strncmp(line, prefix, strlen(prefix));
}

constexpr const char *case_tag = "case-";

/* the rule of a command that ends a child of the server, or the server when
   it has a child that lasts; vbuild is the shell's parent.  ($$: a
   manifest's $) */
constexpr const char *kill_rule =
    "rule kill\n  command = while :; do "
    "for s in $$(cat /proc/$$PPID/task/*/children); do "
    "grep -qs compile-server /proc/$$s/cmdline || continue; "
    "for c in $$(cat /proc/$$s/task/$$s/children); do "
    "sleep 0.2; test -d /proc/$$c || continue; "
    "kill -%s $$%s && touch $out && exit 0; "
    "done; done; sleep 0.01; done\n";

void flags_of(const Build &build, const Unit &unit,
              common::vector<char *> *flags)
{
    const Host &h = *suite.host;
    for (const char *flag : {"-nostdinc", "-I"})
        flags->push_back(text_dup(flag));
    flags->push_back(text_format("%s/src/test/rt/include", h.source_root));
    flags->push_back(text_dup("-isystem"));
    flags->push_back(text_format("%s/freestanding", h.headers));
    for (const char *flag :
         {"-x", "c++", "-std=c++20", "-fno-PIE", "-MD", "-MT", "unit",
          static_cast<const char *>(suite.options->level), "-iquote"})
        flags->push_back(text_dup(flag));
    flags->push_back(text_dup(suite.run_tests));
    flags->push_back(text_dup("-iquote"));
    flags->push_back(text_dup(build.directory));
    if (build.quiet)
        flags->push_back(text_dup("-w"));
    if (build.quoted)
        for (const char *flag : {"-MQ", "a #target"})
            flags->push_back(text_dup(flag));
    if (build.chosen) {
        flags->push_back(text_dup("-I"));
        flags->push_back(text_format("%s-library", suite.fixtures));
    } else if (starts_with(build.tag, case_tag)) {
        flags->push_back(text_dup("-isystem"));
        flags->push_back(text_format("%s-library", suite.fixtures));
    }
    for (const char *flag : unit.flags)
        flags->push_back(text_dup(flag));
    if (build.oversized && !strcmp(unit.expect, "no-server"))
        flags->push_back(text_format("-DOVERSIZED=%067000d", 0));
    if (build.added) {
        /* (a file beside the unit is found by the search path too) */
        flags->push_back(text_dup("-I"));
        flags->push_back(text_dup(build.headers));
        if (build.own_pch) {
            flags->push_back(text_dup("-include-pch"));
            flags->push_back(text_dup(build.own_pch));
        }
        if (build.own) {
            flags->push_back(text_dup("-include"));
            flags->push_back(text_dup(build.own));
        }
        return;
    }
    flags->push_back(text_dup("-include"));
    flags->push_back(text_dup(unit.prefix));
}

/* the compile alone, in this process */
void compile_alone(const Build &build, Unit &unit)
{
    static thread_local int scratch_err = -1;
    if (scratch_err < 0) {
        std::array<char, 4096> path = {};
        scratch_err =
            port::file_temporary("diagnostics", path.data(), path.size());
    }
    if (ftruncate(scratch_err, 0) == 0)
        port::file_seek(scratch_err, 0, SEEK_SET);
    char *output = text_format("%s/%s.alone.o", build.directory, unit.name);
    char *depfile = text_format("%s/%s.alone.d", build.directory, unit.name);
    common::vector<char *> argv;
    argv.push_back(text_dup("v++"));
    flags_of(build, unit, &argv);
    for (const char *word : {"-c", static_cast<const char *>(unit.source), "-o",
                             static_cast<const char *>(output), "-MF",
                             static_cast<const char *>(depfile)})
        argv.push_back(text_dup(word));
    remove(output);
    remove(depfile);
    unit.status = vxx::words_run(static_cast<int>(argv.size()), argv.data(),
                                 {.error = scratch_err, .is_alone = true});
    size_t length = 0;
    unit.diagnostics = bytes_of(scratch_err, &length);
    unit.object = file_text(output, &unit.object_length);
    unit.depfile = file_text(depfile, &length);
    for (char *word : argv)
        free(word);
    free(output);
    free(depfile);
}

bool copy_file(const char *from, const char *to)
{
    size_t length = 0;
    char *text = file_text(from, &length);
    if (!text)
        return false;
    FILE *f = fopen(to, "w");
    bool written = f && fwrite(text, 1, length, f) == length;
    if (f)
        fclose(f);
    free(text);
    return written;
}

/* the lines of `text` (which is cut into them) added to `lines` */
void lines_of(char *text, common::vector<char *> *lines)
{
    char *line = text;
    while (line && *line) {
        char *end = strchr(line, '\n');
        if (end)
            *end = 0;
        lines->push_back(line);
        if (!end)
            break;
        line = end + 1;
    }
}

bool line_before(const char *a, const char *b)
{
    return strcmp(a, b) < 0;
}

/* the last field of the report's row of `output`; null when it has none */
char *report_of(const char *report, const char *output)
{
    char *key = text_format("\t%s\t", output);
    const char *row = strstr(report, key);
    free(key);
    if (!row)
        return nullptr;
    const char *end = strchr(row + 1, '\n');
    if (!end)
        end = row + strlen(row);
    const char *field = end;
    while (field > row && field[-1] != '\t')
        field--;
    char *value = text_dup(field);
    value[end - field] = 0;
    return value;
}

/* changed-generated.h as it is before the build rewrites it, or after */
bool write_generated(const Build &build, bool after)
{
    char *generated = text_format("%s/changed-generated.h", build.directory);
    if (build.linked) {
        char *made = text_format("%s/made", build.directory);
        char *to = text_format("%s/file.h", made);
        bool there = port::tree_make(made);
        remove(generated);
        there = there && symlink(to, generated) == 0;
        free(generated);
        free(made);
        generated = to;
        if (!there)
            return false;
    }
    const char *text = "changed-first.h.in";
    if (after)
        text = "changed-second.h.in";
    char *from = text_format("%s/%s", suite.fixtures, text);
    bool written = true;
    if (build.appearing && !after)
        remove(generated);
    else
        written = copy_file(from, generated);
    free(from);
    free(generated);
    return written;
}

/* vbuild builds the units with `jobs`; null when the build is what the compiles alone are */
char *build_and_compare(Build &build, int jobs)
{
    char *directory = text_format("%s/j%d", build.directory, jobs);
    if (!port::tree_make(directory))
        return text_format("cannot make %s", directory);
    char *manifest = text_format("%s/build.ninja", directory);
    FILE *f = fopen(manifest, "w");
    if (!f)
        return text_format("cannot write %s", manifest);
    bool none = !strcmp(build.tag, "prefix-none");
    bool disabled = !strcmp(build.tag, "no-share");
    if (none)
        fprintf(f, "vbuild_prefix = none\n");
    char *before = text_dup("");
    if (build.added && !build.chosen)
        fprintf(f, "vbuild_prefix = %s\n", build.units[0].prefix);
    if (build.disturbed != Build::Disturbed::No && !kills(build))
        fprintf(f, "build %s/rewritten: phony\n", directory);
    for (size_t i = 0; i < build.units.size(); i++) {
        const Unit &unit = build.units[i];
        common::vector<char *> flags;
        flags_of(build, unit, &flags);
        fprintf(f, "rule cxx%zu\n  command = v++", i);
        for (char *flag : flags) {
            fprintf(f, " '%s'", flag);
            free(flag);
        }
        const char *depfile = "$out.d";
        if (build.discarded)
            depfile = "/dev/null";
        fprintf(f, " -c $in -o $out -MF %s\n", depfile);
        fprintf(f, "build %s/%s.o: cxx%zu %s", directory, unit.name, i,
                unit.source);
        if (unit.after)
            fprintf(f, " || %s/rewritten", directory);
        fprintf(f, "\n");
        if (build.changed && !unit.after) {
            char *more =
                text_format("%s %s/%s.o", before, directory, unit.name);
            free(before);
            before = more;
        }
    }
    if (kills(build)) {
        const char *victim = "c";
        if (build.disturbed == Build::Disturbed::KilledServer ||
            build.disturbed == Build::Disturbed::StoppedServer)
            victim = "s";
        const char *signal_name = "KILL";
        if (stops(build))
            signal_name = "STOP";
        fprintf(f, kill_rule, signal_name, victim);
        fprintf(f, "build %s/rewritten: kill\n", directory);
    }
    if (build.changed) {
        /* (as a generator that keeps times, or an archive unpacked) */
        const char *timed = "changed-generated.h";
        if (build.appearing)
            timed = ".";
        char *restore = text_dup("");
        if (build.restored)
            restore = text_format("touch -r %s/stamp %s/%s && ", directory,
                                  build.directory, timed);
        char *stamp = text_dup("");
        if (build.restored)
            stamp = text_format("touch -r %s/%s %s/stamp && ", build.directory,
                                timed, directory);
        fprintf(f,
                "rule rewrite\n  command = %scat %s/changed-second.h.in "
                "> %s/changed-generated.h && %stouch $out\n",
                stamp, suite.fixtures, build.directory, restore);
        fprintf(f, "build %s/rewritten: rewrite ||%s\n", directory, before);
    }
    fclose(f);
    if (build.changed) {
        write_generated(build, false);
        /* (the server takes a file written as it begins for one being
           written) */
        struct timespec pause = {.tv_sec = 0, .tv_nsec = 50 * 1000 * 1000};
        nanosleep(&pause, nullptr);
    }
    const char *share = "";
    if (build.chosen) {
        /* (vbuild chooses headers when it is asked to) */
        share = "--share-headers";
        char *unasked = command_output(
            text_format("cd '%s' && rm -rf .vbuild && '%s' -k 0 -j %d -d "
                        "report=report.tsv >/dev/null 2>&1; "
                        "tail -n +2 report.tsv | cut -f7 | grep -x shared",
                        directory, suite.vbuild, jobs));
        if (*unasked)
            return text_dup("headers shared without --share-headers");
    }
    if (disabled)
        share = "--no-share-headers --share-headers";
    if (none)
        share = "--share-headers";
    const bool verifies =
        jobs == 6 || build.disturbed == Build::Disturbed::Differs;
    const char *verify = "";
    if (verifies)
        verify = "--verify-shared=100%";
    if (build.disturbed == Build::Disturbed::TimeLimit)
        verify = "--shared-time-limit=1";
    /* (more than a compile takes: what is left waiting is what is stopped) */
    if (stops(build))
        verify = "--shared-time-limit=4";
    char *command =
        text_format("cd '%s' && rm -rf .vbuild && timeout 120 '%s' %s %s -k 0 "
                    "-j %d -d report=report.tsv 2>&1",
                    directory, suite.vbuild, share, verify, jobs);
    char *printed = command_output(command);
    char *report_path = text_format("%s/report.tsv", directory);
    size_t length = 0;
    char *report = file_text(report_path, &length);
    if (!report)
        return text_format("-j %d: vbuild wrote no report\n%s", jobs, printed);

    if (build.disturbed == Build::Disturbed::Differs) {
        if (strstr(printed, "differs-dated.cpp (differences: object)") &&
            strstr(printed, "standalone copy at ") &&
            !strstr(printed, "differs-other.cpp (differences") &&
            strstr(printed, "vbuild: build stopped"))
            return nullptr;
        return text_format("a difference that --verify-shared did not "
                           "report\n%s",
                           printed);
    }
    if (build.disturbed != Build::Disturbed::No) {
        const char *ended = "ended\tfailed\n";
        if (build.disturbed == Build::Disturbed::KilledServer ||
            build.disturbed == Build::Disturbed::StoppedServer)
            ended = "\tno-server\n";
        if (!strstr(report, ended))
            return text_format("-j %d: nothing was ended\n%s\n%s", jobs, report,
                               printed);
    }
    if (strstr(printed, "vbuild: shared verification failed"))
        return text_dup(printed);
    if ((disabled || none) && strstr(report, "boundary\t"))
        return text_format("sharing disabled but a server ran\n%s", report);
    if (build.quoted && verifies && !disabled && !none &&
        !strstr(report, "\tverified\tshared\n"))
        return text_format("no shared job verified\n%s", report);
    char *why = nullptr;
    if (build.choice) {
        char *chosen = command_output(
            text_format("cat '%s'/.vbuild/prefix-*.h 2>&1 | "
                        "sed 's,%s/,,;s,%s-library/,library/,'",
                        directory, build.directory, suite.fixtures));
        if (strcmp(chosen, build.choice))
            return text_format("-j %d: vbuild chose\n%s", jobs, chosen);
    }
    for (size_t i = 0; i < build.units.size() && !why; i++) {
        const Unit &unit = build.units[i];
        char *output = text_format("%s/%s.o", directory, unit.name);
        char *depfile = text_format("%s.d", output);
        size_t object_length = 0;
        char *object = file_text(output, &object_length);
        char *dependencies = file_text(depfile, &length);
        char *row = report_of(report, output);
        if (unit.status) {
            if (object || row)
                why = text_format("-j %d: %s fails alone and was built", jobs,
                                  unit.name);
            /* (one that is missed may be ill-formed for what it lacks; one of
               cxx/run may need a target's headers) */
            else if (!build.quiet && starts_with(unit.expect, "shared"))
                why = text_format("%s fails alone, the test says %s", unit.name,
                                  unit.expect);
        } else if (!object || object_length != unit.object_length ||
                   memcmp(object, unit.object, object_length)) {
            why = text_format("-j %d: %s: the object is not the compile's "
                              "alone",
                              jobs, unit.name);
        } else if (!build.discarded && (!dependencies || !unit.depfile ||
                                        strcmp(dependencies, unit.depfile))) {
            why = text_format("-j %d: %s: the depfile is not the compile's "
                              "alone",
                              jobs, unit.name);
        } else if (!row ||
                   strcmp(row, (none || disabled) ? "-" : unit.expect)) {
            const char *got = "no row";
            if (row)
                got = row;
            /* after the header is rewritten the first compile finds the
               server gone; another is told so too, or goes to a new one */
            if (!(unit.after && row && !strcmp(row, "shared")) &&
                (!row || build.disturbed == Build::Disturbed::No))
                why = text_format("-j %d: %s: %s, the test says %s", jobs,
                                  unit.name, got, unit.expect);
        }
        free(output);
        free(depfile);
        free(object);
        free(dependencies);
        free(row);
    }
    /* the summary counts what the report's rows say */
    if (!why && build.disturbed == Build::Disturbed::No) {
        size_t compiles = 0;
        size_t shared = 0;
        size_t servers = 0;
        char *rows = text_dup(report);
        common::vector<char *> all;
        lines_of(rows, &all);
        for (const char *line : all) {
            servers += starts_with(line, "boundary\t");
            if (!starts_with(line, "compile\t"))
                continue;
            compiles++;
            const char *last = strrchr(line, '\t');
            shared += last && (!strcmp(last, "\tshared") ||
                               !strcmp(last, "\tshared-own"));
        }
        free(rows);
        /* (one that failed has no row) */
        for (const char *at = printed; (at = strstr(at, "FAILED: ")); at++)
            compiles++;
        char *said = text_format("vbuild: headers shared by %zu of %zu "
                                 "compiles",
                                 shared, compiles);
        if ((strstr(printed, said) != nullptr) != (servers != 0))
            why = text_format("-j %d: the report has %zu servers, and not in "
                              "what was printed: %s\n%s",
                              jobs, servers, said, printed);
        free(said);
    }
    /* what the build printed: the compiles' lines, in any order */
    if (!why) {
        common::vector<char *> expected, got;
        common::vector<char *> copies;
        for (const Unit &unit : build.units) {
            copies.push_back(text_dup(unit.diagnostics));
            lines_of(copies.back(), &expected);
        }
        char *shown = text_dup(printed);
        common::vector<char *> all;
        lines_of(shown, &all);
        for (size_t i = 0; i < all.size(); i++) {
            const char *line = all[i];
            if (starts_with(line, "FAILED: ")) {
                i++; /* its command */
                continue;
            }
            if (starts_with(line, "vbuild: ") ||
                (line[0] == '[' && strstr(line, "] ")))
                continue;
            got.push_back(all[i]);
        }
        std::sort(expected.begin(), expected.end(), line_before);
        std::sort(got.begin(), got.end(), line_before);
        if (expected.size() != got.size())
            why = text_format("-j %d: the build printed %u lines, the "
                              "compiles alone %u\n%s",
                              jobs, got.size(), expected.size(), printed);
        for (size_t i = 0; i < expected.size() && !why; i++)
            if (strcmp(expected[i], got[i]))
                why = text_format("-j %d: the build printed\n%s\nand a "
                                  "compile alone\n%s",
                                  jobs, got[i], expected[i]);
        for (char *copy : copies)
            free(copy);
        free(shown);
    }
    free(printed);
    free(report);
    free(command);
    free(directory);
    return why;
}

/* the first word of a file's first comment */
char *first_word(const char *source)
{
    const char *at = source;
    while (*at == '/' || *at == ' ')
        at++;
    const char *end = at;
    while (*end && *end != ':' && *end != ',' && *end != ' ' && *end != '\n')
        end++;
    char *word = text_dup(at);
    word[end - at] = 0;
    return word;
}

/* the unit's result, of the first word of its first comment, and its flags */
void unit_expects(Unit *unit, const char *source)
{
    unit->expect = first_word(source);
    directive_words(source, "boundary-flags", &unit->flags);
}

/* a fixture build: NAME-*.cpp with NAME.h */
void fixture_units(Build *build, const char *name)
{
    const std::array<const char *, 1> suffixes = {".cpp"};
    common::vector<char *> files;
    files_below(suite.fixtures, suffixes.data(), 1, &files);
    size_t length = strlen(name);
    for (char *file : files) {
        if (strncmp(file, name, length) || file[length] != '-')
            continue;
        Unit unit;
        unit.source = text_format("%s/%s", suite.fixtures, file);
        unit.name = text_dup(file);
        unit.prefix = text_format("%s/%s.h", suite.fixtures, name);
        size_t size = 0;
        char *source = file_text(unit.source, &size);
        unit_expects(&unit, source);
        unit.after = !strcmp(unit.expect, "after");
        if (unit.after || !strcmp(unit.expect, "before")) {
            free(unit.expect);
            unit.expect = text_dup("shared");
            if (unit.after)
                unit.expect = text_dup("no-server");
        }
        free(source);
        build->units.push_back(unit);
    }
}

/* own.h precompiled by `source`, a file with nothing in it (CMake's
   cmake_pch.hxx.cxx) */
bool own_precompiled(Build *build, const char *source)
{
    char *output = text_format("%s/own.pch", build->directory);
    common::vector<char *> argv;
    argv.push_back(text_dup("v++"));
    flags_of(*build, Unit{}, &argv);
    for (const char *word : {"-x", "c++-header", "-c", source, "-o",
                             static_cast<const char *>(output)})
        argv.push_back(text_dup(word));
    build->own_pch = output;
    return vxx::words_run(static_cast<int>(argv.size()), argv.data(),
                          {.is_alone = true}) == 0;
}

/* the build of cases/NAME.txt: what the case is, then its files, each behind
   a line `//--- FILE`; all.h is the -include file, own.h the commands' own,
   precompiled when there is an own.cxx; false when it cannot be written */
bool case_units(Build *build, const char *name)
{
    constexpr const char *marker = "//--- ";
    char *path = text_format("%s/cases/%s.txt", suite.fixtures, name);
    size_t size = 0;
    char *text = file_text(path, &size);
    free(path);
    if (!text)
        return false;
    build->headers = build->directory;
    char *at = strstr(text, marker);
    bool written = at;
    char *precompiles = nullptr;
    while (at && written) {
        char *file = at + strlen(marker);
        char *body = strchr(file, '\n');
        if (!body)
            break;
        *body++ = 0;
        at = strstr(body, marker);
        if (at)
            *at = 0;
        if (!strcmp(file, "chosen")) {
            build->chosen = true;
            build->choice = text_dup(body);
            if (at)
                *at = *marker;
            continue;
        }
        char *to = text_format("%s/%s", build->directory, file);
        FILE *f = fopen(to, "w");
        written = f && fputs(body, f) >= 0;
        if (f)
            fclose(f);
        if (at)
            *at = *marker;
        if (!strcmp(file, "own.h"))
            build->own = text_dup(to);
        if (!strcmp(file, "own.cxx"))
            precompiles = text_dup(to);
        if (!strstr(file, ".cpp")) {
            free(to);
            continue;
        }
        Unit unit;
        unit.source = to;
        unit.name = text_dup(file);
        unit.prefix = text_format("%s/all.h", build->directory);
        if (at)
            *at = 0;
        unit_expects(&unit, body);
        if (at)
            *at = *marker;
        build->units.push_back(unit);
    }
    free(text);
    if (written && precompiles)
        written = own_precompiled(build, precompiles);
    free(precompiles);
    return written;
}

/* the tests of src/test/cxx/run by their #include lines: a file P for each
   set that two tests or more have */
void run_units(Build *build)
{
    const std::array<const char *, 1> suffixes = {".cpp"};
    common::vector<char *> files;
    files_below(suite.run_tests, suffixes.data(), 1, &files);
    common::vector<char *> includes; /* of each unit */
    for (char *file : files) {
        char *path = text_format("%s/%s", suite.run_tests, file);
        size_t size = 0;
        char *source = file_text(path, &size);
        common::vector<char *> own;
        if (source)
            run_flag_words(source, path, &own);
        if (!source || !own.empty()) {
            free(path);
            free(source);
            continue;
        }
        char *lines = text_dup("");
        const char *line = source;
        while (*line) {
            const char *end = strchr(line, '\n');
            size_t length = strlen(line);
            if (end)
                length = static_cast<size_t>(end - line) + 1;
            if (!strncmp(line, "#include", 8)) {
                char *more = text_format("%s%.*s", lines,
                                         static_cast<int>(length), line);
                free(lines);
                lines = more;
            }
            line += length;
        }
        if (!*lines) {
            free(lines);
            free(path);
            free(source);
            continue;
        }
        Unit unit;
        unit.source = path;
        unit.name = text_dup(file);
        for (char *c = unit.name; *c; c++)
            if (*c == '/')
                *c = '.';
        unit.expect = text_dup("shared");
        if (strstr(source, "vbuild-boundary: no-server")) {
            unit.expect = text_dup("no-server");
        } else if (strstr(source, "cxx-boundary: missed")) {
            unit.expect = text_dup("missed");
        }
        free(source);
        build->units.push_back(unit);
        includes.push_back(lines);
    }
    /* the sets: a unit's is the first unit's with the same lines */
    common::vector<Unit> grouped;
    for (size_t i = 0; i < build->units.size(); i++) {
        size_t first = i, members = 0;
        for (size_t k = 0; k < build->units.size(); k++) {
            if (strcmp(includes[k], includes[i]))
                continue;
            if (!members)
                first = k;
            members++;
        }
        if (members < 2)
            continue;
        Unit unit = build->units[i];
        unit.prefix = text_format("%s/set-%zu.h", build->directory, first);
        if (first == i) {
            FILE *f = fopen(unit.prefix, "w");
            if (f) {
                fputs(includes[i], f);
                fclose(f);
            }
        }
        grouped.push_back(unit);
    }
    build->units.clear();
    for (const Unit &unit : grouped)
        build->units.push_back(unit);
}

/* whose the -include file is (Named: the command's own), and whether the
   build writes a header of it meanwhile */
enum class How {
    Named,
    Quoted,
    Discarded,
    Changed,
    Added,
    Rewritten,
    Appearing,
    Linked,
    Restored,
    RestoredDirectory,
    Oversized,
    TimeLimit,
    KilledChild,
    KilledServer,
    StoppedChild,
    StoppedServer,
    Differs,
    Chosen
};
struct Kind {
    const char *tag;
    const char *fixtures;
    How how;
};
constexpr std::array<Kind, 41> kinds = {{
    {.tag = "cxx-run", .fixtures = "", .how = How::Named},
    {.tag = "warn", .fixtures = "warn", .how = How::Named},
    {.tag = "dated", .fixtures = "dated", .how = How::Named},
    {.tag = "completed", .fixtures = "completed", .how = How::Named},
    {.tag = "changed", .fixtures = "changed", .how = How::Changed},
    {.tag = "rewritten", .fixtures = "rewritten", .how = How::Rewritten},
    {.tag = "appearing", .fixtures = "appearing", .how = How::Appearing},
    {.tag = "linked", .fixtures = "appearing", .how = How::Linked},
    {.tag = "restored", .fixtures = "changed", .how = How::Restored},
    {.tag = "restored-directory",
     .fixtures = "appearing",
     .how = How::RestoredDirectory},
    {.tag = "oversized", .fixtures = "oversized", .how = How::Oversized},
    {.tag = "prefix-none", .fixtures = "quoted", .how = How::Quoted},
    {.tag = "no-share", .fixtures = "quoted", .how = How::Quoted},
    {.tag = "quoted", .fixtures = "quoted", .how = How::Quoted},
    {.tag = "discarded", .fixtures = "quoted", .how = How::Discarded},
    {.tag = "named", .fixtures = "named", .how = How::Added},
    {.tag = "added", .fixtures = "added", .how = How::Added},
    {.tag = "emitted", .fixtures = "emitted", .how = How::Added},
    {.tag = "kept", .fixtures = "kept", .how = How::Added},
    {.tag = "ordered", .fixtures = "ordered", .how = How::Added},
    {.tag = "started", .fixtures = "started", .how = How::Added},
    {.tag = "leaning", .fixtures = "leaning", .how = How::Added},
    {.tag = "altered", .fixtures = "altered", .how = How::Added},
    {.tag = "instantiated", .fixtures = "instantiated", .how = How::Added},
    {.tag = "defined", .fixtures = "defined", .how = How::Added},
    {.tag = "within", .fixtures = "within", .how = How::Added},
    {.tag = "unbalanced", .fixtures = "unbalanced", .how = How::Added},
    {.tag = "counted", .fixtures = "counted", .how = How::Added},
    {.tag = "rounded", .fixtures = "rounded", .how = How::Added},
    {.tag = "packed", .fixtures = "packed", .how = How::Added},
    {.tag = "weakened", .fixtures = "weakened", .how = How::Added},
    {.tag = "diagnosed", .fixtures = "diagnosed", .how = How::Added},
    {.tag = "renamed", .fixtures = "renamed", .how = How::Added},
    {.tag = "time-limit", .fixtures = "slow", .how = How::TimeLimit},
    {.tag = "killed-child", .fixtures = "slow", .how = How::KilledChild},
    {.tag = "killed-server", .fixtures = "slow", .how = How::KilledServer},
    {.tag = "stopped-child", .fixtures = "slow", .how = How::StoppedChild},
    {.tag = "stopped-server", .fixtures = "slow", .how = How::StoppedServer},
    {.tag = "differs", .fixtures = "differs", .how = How::Differs},
    {.tag = "language", .fixtures = "language", .how = How::Added},
    {.tag = "chosen", .fixtures = "chosen", .how = How::Chosen},
}};

constexpr Kind a_case = {.tag = "case", .fixtures = "cases", .how = How::Added};

char *judge_build(void *, const Instance &instance)
{
    Build build;
    build.tag = instance.test;
    build.directory = text_format("%s/%s", suite.scratch, build.tag);
    if (!port::tree_make(build.directory))
        return text_format("cannot make %s", build.directory);
    const bool run = !strcmp(build.tag, "cxx-run");
    const bool one = starts_with(build.tag, case_tag);
    build.headers = suite.fixtures;
    const Kind *kind = &a_case;
    if (!one) {
        kind = kinds.data();
        while (strcmp(kind->tag, build.tag))
            kind++;
    }
    build.linked = kind->how == How::Linked;
    build.restored =
        kind->how == How::Restored || kind->how == How::RestoredDirectory;
    build.appearing = kind->how == How::Appearing ||
                      kind->how == How::RestoredDirectory || build.linked;
    build.oversized = kind->how == How::Oversized;
    build.discarded = kind->how == How::Discarded;
    build.quoted = kind->how == How::Quoted || build.discarded;
    build.changed = kind->how == How::Changed || kind->how == How::Rewritten ||
                    kind->how == How::Restored || build.appearing;
    build.chosen = kind->how == How::Chosen;
    if (kind->how == How::TimeLimit)
        build.disturbed = Build::Disturbed::TimeLimit;
    if (kind->how == How::KilledChild)
        build.disturbed = Build::Disturbed::KilledChild;
    if (kind->how == How::KilledServer)
        build.disturbed = Build::Disturbed::KilledServer;
    if (kind->how == How::StoppedChild)
        build.disturbed = Build::Disturbed::StoppedChild;
    if (kind->how == How::StoppedServer)
        build.disturbed = Build::Disturbed::StoppedServer;
    if (kind->how == How::Differs)
        build.disturbed = Build::Disturbed::Differs;
    build.added = kind->how != How::Named && kind->how != How::Changed &&
                  kind->how != How::Restored && !build.quoted;
    if (run) {
        build.quiet = true;
        run_units(&build);
    } else if (one) {
        if (!case_units(&build, build.tag + strlen(case_tag)))
            return text_format("%s: cannot write its files", build.tag);
    } else {
        fixture_units(&build, kind->fixtures);
    }
    if (build.units.size() < 2)
        return text_format("%s: no compiles to share", build.tag);
    /* the compiles alone; of `changed`, those after the header's second
       text first, so that the build begins with the first */
    for (const bool after : {true, false}) {
        if (build.changed && !write_generated(build, after))
            return text_format("%s: cannot write its header", build.tag);
        for (Unit &unit : build.units)
            if (unit.after == after)
                compile_alone(build, unit);
    }
    if (build.disturbed != Build::Disturbed::No)
        return build_and_compare(build, 8);
    char *why = nullptr;
    if (!build.oversized) /* (behind the others in the queue) */
        why = build_and_compare(build, 1);
    if (!why)
        why = build_and_compare(build, 6);
    /* a test's result is one it gets: a build where nothing is shared
       passes none of the above by being the compiles alone */
    return why;
}

int run_vbuild_boundary(const Host &h, const Options &o)
{
    suite.host = &h;
    suite.options = &o;
    suite.run_tests = text_format("%s/src/test/cxx/run", h.source_root);
    suite.fixtures = text_format("%s/src/test/vbuild/boundary", h.source_root);
    char *scratch = text_format("%s/build", h.source_root);
    if (o.out_directory)
        scratch = text_dup(o.out_directory);
    suite.scratch = text_format("%s/vbuild-boundary", scratch);
    if (!port::tree_make(suite.scratch)) {
        fprintf(stderr, "vtest: cannot make %s\n", suite.scratch);
        return 1;
    }
    /* (vbuild takes the .. out of a path, as ninja does: the report and the
       depfiles name the files without) */
    suite.scratch = realpath(suite.scratch, nullptr);
    if (!suite.scratch)
        return 1;
    /* vbuild is built beside vtest (the target vbuild) */
    std::array<char, 4096> self = {};
    ssize_t length = readlink("/proc/self/exe", self.data(), self.size() - 1);
    if (length <= 0)
        return 1;
    char *slash = strrchr(self.data(), '/');
    if (slash)
        *slash = 0;
    suite.vbuild = text_format("%s/vbuild", self.data());
    if (!file_exists(suite.vbuild)) {
        fprintf(stderr,
                "vtest: vbuild-boundary: no %s (build the target "
                "vbuild)\n",
                suite.vbuild);
        return 1;
    }
    Collector collector;
    for (const Kind &kind : kinds)
        collector.test(kind.tag);
    char *cases = text_format("%s/cases", suite.fixtures);
    const std::array<const char *, 1> suffixes = {".txt"};
    common::vector<char *> files;
    files_below(cases, suffixes.data(), 1, &files);
    for (char *file : files) {
        file[strlen(file) - strlen(suffixes[0])] = 0;
        collector.test(text_format("%s%s", case_tag, file));
    }
    return collector_run("vbuild-boundary", collector, judge_build, nullptr, o);
}

Suite vbuild_boundary_suite = {
    .name = "vbuild-boundary",
    .covers = "src/bin/vbuild src/vroom src/frontend/cplusplus",
    .about = "vbuild's compiles forked at the boundary after their -include "
             "files = each compile alone (src/test/cxx/run, "
             "src/test/vbuild/boundary)",
    .run = run_vbuild_boundary};
SuiteRegistration vbuild_boundary_registration(&vbuild_boundary_suite);

} // namespace

} // namespace vtest_suite
