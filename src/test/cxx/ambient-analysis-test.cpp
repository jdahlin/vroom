/*
 * ambient-analysis-test.cpp: SEP-1 S2 isolation, concurrency, longjmp recovery,
 * and prefix copy-on-write tests for sema::current_analysis().
 */
#include <atomic>
#include <setjmp.h>
#include <stdio.h>
#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif
#include "common/fail.h"
#include "frontend/cplusplus/compile.h"
#include "frontend/cplusplus/cplusplus.h"
#include "frontend/cplusplus/parse.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/class.h"
#include "port/thread.h"

namespace
{

using namespace cplusplus;

struct Unit {
    DiagnosticOptions diag_opts;
    DiagnosticConsumer diagnostics{diag_opts};
    ImplementationDefinedBehavior behavior;
    SourceFiles files{behavior, diagnostics};
    PreprocessorOptions pp_opts;
    Preprocessor pp{files, pp_opts};
    TokenStream tokens{pp};
    SyntaxTree tree;
    DeclaredNames names;
    Parser parse{tokens, tree, names, diagnostics};
    SemanticAnalysis analysis{tree, tokens, parse, diagnostics};

    Unit()
    {
        diagnostics.files = files;
        pp_opts.predefined_macros = false;
    }

    void compile(const char *source)
    {
        pp_opts.main_from_memory = true;
        pp_opts.main_text = source;
        pp_opts.main_length = strlen(source);
        VCHECK(pp.start("<test>"));
        parse.translation_unit();
        analysis.tree_grew();
        sema::AnalysisBoundary::with(analysis,
                                     [&]() { analysis.translation_unit(); });
    }
};

sema::Class find_class_s(const SemanticAnalysis &analysis)
{
    for (uint32_t i = 1; i < analysis.entity_table.size(); i++) {
        EntityIndex idx{i};
        const Entity &e = analysis.entity_table[idx];
        if (e.kind == Entity::Kind::ClassType)
            return analysis.class_of(idx);
    }
    VBUG("test class S not found");
}

void test_nested_and_threads(const Unit &a, const Unit &b, sema::Class cls)
{
    /* 1. Nested binding: A -> B -> restored A */
    sema::AnalysisBoundary::with(a.analysis, [&]() {
        VCHECK(cls.complete());
        VCHECK(cls.size() == 4);
        VCHECK(!cls.dynamic());
        sema::AnalysisBoundary::with(b.analysis, [&]() {
            VCHECK(cls.complete());
            VCHECK(cls.size() == 24);
            VCHECK(cls.dynamic());
        });
        VCHECK(cls.size() == 4);
        VCHECK(!cls.dynamic());
    });
    VCHECK(cplusplus_analysis_binding_save() == nullptr);

    /* 2. Two threads synchronized between reads */
    std::atomic<int> phase{0};
    port::OwnedThread worker([&]() {
        sema::AnalysisBoundary::with(b.analysis, [&]() {
            VCHECK(cls.size() == 24);
            VCHECK(cls.dynamic());
            phase.store(1, std::memory_order_release);
            while (phase.load(std::memory_order_acquire) < 2) {
            }
            VCHECK(cls.size() == 24);
            VCHECK(cls.dynamic());
        });
        VCHECK(cplusplus_analysis_binding_save() == nullptr);
    });
    sema::AnalysisBoundary::with(a.analysis, [&]() {
        while (phase.load(std::memory_order_acquire) < 1) {
        }
        VCHECK(cls.size() == 4);
        VCHECK(!cls.dynamic());
        phase.store(2, std::memory_order_release);
        VCHECK(cls.size() == 4);
        VCHECK(!cls.dynamic());
    });
    worker.join();
    VCHECK(cplusplus_analysis_binding_save() == nullptr);
}

#ifndef _WIN32
void test_unbound_fails_in_child()
{
    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    VCHECK(pid >= 0);
    if (pid == 0) {
        /* Silence expected internal error diagnostic in child. */
        common::job_fail_fd = -1;
        (void)sema::current_analysis();
        _exit(0);
    }
    int status = 0;
    VCHECK(waitpid(pid, &status, 0) == pid);
    VCHECK(WIFEXITED(status));
    VCHECK(WEXITSTATUS(status) == common::internal_error_status);
}
#endif

void test_longjmp_recovery(const Unit &a, const Unit &b, sema::Class cls)
{
    jmp_buf jb;
    const void *saved = cplusplus_analysis_binding_save();
    VCHECK(saved == nullptr);
    int jumped = setjmp(jb);
    if (jumped) {
        common::job_jb = nullptr;
        common::job_fail_fd = 2;
        cplusplus_analysis_binding_restore(saved);
        (void)common::job_failure_status();
    } else {
        common::job_jb = &jb;
        common::job_fail_fd = -1;
        sema::AnalysisBoundary::with(a.analysis, [&]() {
            VCHECK(cls.size() == 4);
            common::job_fail("forced S2 recovery test");
        });
    }
    /* Binding must be restored immediately after recovery, before next job. */
    VCHECK(cplusplus_analysis_binding_save() == nullptr);

    /* Next valid job on the same thread succeeds cleanly. */
    sema::AnalysisBoundary::with(b.analysis, [&]() {
        VCHECK(cls.size() == 24);
        VCHECK(cls.dynamic());
    });
    VCHECK(cplusplus_analysis_binding_save() == nullptr);
}

#ifndef _WIN32
void test_prefix_copy_on_write()
{
    /* Prefix declares forward struct S; two children complete it differently. */
    char hdr_path[] = "/tmp/vcc-sep1-prefix-XXXXXX.h";
    int fd = mkstemps(hdr_path, 2);
    VCHECK(fd >= 0);
    const char *hdr_src = "struct S;\n";
    VCHECK(write(fd, hdr_src, strlen(hdr_src)) ==
           static_cast<ssize_t>(strlen(hdr_src)));
    close(fd);

    OwnedObject<Unit> prefix_obj;
    Unit &prefix = *prefix_obj;
    prefix.pp_opts.stop_before_main = true;
    char inc_line[128];
    snprintf(inc_line, sizeof(inc_line), "#include \"%s\"\n", hdr_path);
    for (const char *p = inc_line; *p; p++)
        prefix.pp_opts.command_line.append(*p);
    VCHECK(prefix.pp.start("<prefix>"));
    OwnedArray<NodeIndex> prefix_nodes;
    prefix.parse.prefix_declarations(&prefix_nodes);
    unlink(hdr_path);
    prefix.analysis.tree_grew();
    sema::AnalysisBoundary::with(prefix.analysis, [&]() {
        prefix.analysis.begin_translation_unit();
        prefix.analysis.analyse_declarations(prefix_nodes.data(),
                                             prefix_nodes.size());
        prefix.analysis.note_prefix_end(prefix.tokens.made(), true);
        prefix.tokens.freeze(true);
        prefix.analysis.type_table.freeze(true);
        prefix.analysis.entity_table.freeze_details(true);
    });
    sema::Class prefix_s = find_class_s(prefix.analysis);

    auto run_child = [&](const char *tail, uint64_t expected_size) {
        OwnedObject<Unit> child_obj;
        Unit &child = *child_obj;
        child.files.share_from(prefix.files);
        child.pp.share_from(prefix.pp);
        child.diagnostics.share_from(prefix.diagnostics);
        child.tokens.share_from(prefix.tokens);
        child.tree.share_from(prefix.tree);
        child.names.share_from(prefix.names);
        child.parse.share_from(prefix.parse);
        sema::AnalysisBoundary::with(child.analysis, [&]() {
            child.analysis.share_from(prefix.analysis);
            child.pp_opts.main_from_memory = true;
            child.pp_opts.main_text = tail;
            child.pp_opts.main_length = strlen(tail);
            VCHECK(child.pp.enter_main("<child>"));
            child.tokens.resume();
            {
                SyntaxScope no_views(none_value);
                child.parse.translation_unit();
            }
            child.analysis.tree_grew();
            OwnedArray<NodeIndex> all;
            child.tree.declarations(&all);
            child.analysis.analyse_declarations(
                all.data() + prefix_nodes.size(),
                all.size() - prefix_nodes.size());
            child.analysis.end_translation_unit();
            VCHECK(prefix_s.complete());
            VCHECK(prefix_s.size() == expected_size);
        });
    };

    run_child("struct S { int x; };\n", 4);
    run_child("struct S { double a, b; };\n", 16);

    /* Prefix itself must remain unchanged (still incomplete). */
    sema::AnalysisBoundary::with(prefix.analysis,
                                 [&]() { VCHECK(!prefix_s.complete()); });
}
#endif

} // namespace

int main()
{
    OwnedObject<Unit> a_obj;
    Unit &a = *a_obj;
    a.compile("struct S { int x; };\n");
    OwnedObject<Unit> b_obj;
    Unit &b = *b_obj;
    b.compile("struct S { long a; long b; virtual void f(); };\n");

    sema::Class cls_a = find_class_s(a.analysis);
    sema::Class cls_b = find_class_s(b.analysis);
    VCHECK(cls_a.index() == cls_b.index());

    test_nested_and_threads(a, b, cls_a);
#ifndef _WIN32
    test_unbound_fails_in_child();
#endif
    test_longjmp_recovery(a, b, cls_a);
#ifndef _WIN32
    test_prefix_copy_on_write();
#endif

    printf("ambient-analysis-test: ok\n");
    return 0;
}
