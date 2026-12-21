/*
 * ambient-analysis-test.cpp: SEP-1 S2 isolation, concurrency, longjmp recovery,
 * and prefix copy-on-write tests for sema::current_analysis().
 */
#include <array>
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
#include "frontend/pp/pp.h"
#include "port/thread.h"

namespace cplusplus
{
namespace
{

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
        pp::Opts opts{};
        opts.main_src = source;
        opts.main_len = strlen(source);
        opts.main = "<test>";
        opts.predef = "";
        opts.cxx = 20;
        pp::Context *ctx = pp::pp_open(&opts);
        VCHECK(ctx);
        tokens.read_c_preprocessor(*ctx);
        parse.translation_unit();
        analysis.tree_grew();
        sema::AnalysisBoundary::with(analysis,
                                     [&]() { analysis.translation_unit(); });
        pp::pp_close(ctx);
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
        VCHECK(cls.byte_size() == 4);
        VCHECK(!cls.dynamic());
        sema::AnalysisBoundary::with(b.analysis, [&]() {
            VCHECK(cls.complete());
            VCHECK(cls.byte_size() == 24);
            VCHECK(cls.dynamic());
        });
        VCHECK(cls.byte_size() == 4);
        VCHECK(!cls.dynamic());
    });
    VCHECK(cplusplus_analysis_binding_save() == nullptr);

    /* 2. Two threads synchronized between reads */
    std::atomic<int> phase{0};
    port::OwnedThread worker([&]() {
        sema::AnalysisBoundary::with(b.analysis, [&]() {
            VCHECK(cls.byte_size() == 24);
            VCHECK(cls.dynamic());
            phase.store(1, std::memory_order_release);
            while (phase.load(std::memory_order_acquire) < 2) {
            }
            VCHECK(cls.byte_size() == 24);
            VCHECK(cls.dynamic());
        });
        VCHECK(cplusplus_analysis_binding_save() == nullptr);
    });
    sema::AnalysisBoundary::with(a.analysis, [&]() {
        while (phase.load(std::memory_order_acquire) < 1) {
        }
        VCHECK(cls.byte_size() == 4);
        VCHECK(!cls.dynamic());
        phase.store(2, std::memory_order_release);
        VCHECK(cls.byte_size() == 4);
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
        VCHECK(common::job_failure_status() == 1);
    } else {
        common::job_jb = &jb;
        common::job_fail_fd = -1;
        sema::AnalysisBoundary::with(a.analysis, [&]() {
            VCHECK(cls.byte_size() == 4);
            common::job_fail("forced S2 recovery test");
        });
    }
    /* Binding must be restored immediately after recovery, before next job. */
    VCHECK(cplusplus_analysis_binding_save() == nullptr);

    /* Next valid job on the same thread succeeds cleanly. */
    sema::AnalysisBoundary::with(b.analysis, [&]() {
        VCHECK(cls.byte_size() == 24);
        VCHECK(cls.dynamic());
    });
    VCHECK(cplusplus_analysis_binding_save() == nullptr);
}

#ifndef _WIN32
/* a shared prefix made of header text, and members compiled on it */
struct PrefixUnit {
    OwnedObject<Unit> object;
    OwnedArray<NodeIndex> nodes;
    pp::Context *context = nullptr;

    /* early: instantiate what the prefix wants before its end
       (-fcxx-prefix-early) */
    PrefixUnit(const char *hdr_src, bool early)
    {
    std::array<char, 32> hdr_path{"/tmp/vcc-sep1-prefix-XXXXXX.h"};
        int fd = mkstemps(hdr_path.data(), 2);
        VCHECK(fd >= 0);
            VCHECK(write(fd, hdr_src, strlen(hdr_src)) ==
               static_cast<ssize_t>(strlen(hdr_src)));
        close(fd);

        pp::Opts prefix_pp_opts{};
        prefix_pp_opts.main_src = hdr_src;
        prefix_pp_opts.main_len = strlen(hdr_src);
        prefix_pp_opts.main = hdr_path.data();
        prefix_pp_opts.predef = "";
        prefix_pp_opts.cxx = 20;
        context = pp::pp_open(&prefix_pp_opts);
        VCHECK(context);
        Unit &prefix = *object;
        prefix.tokens.read_c_preprocessor(*context);
        prefix.parse.prefix_declarations(&nodes);
        unlink(hdr_path.data());
        prefix.analysis.tree_grew();
        sema::AnalysisBoundary::with(prefix.analysis, [&]() {
            prefix.analysis.begin_translation_unit();
            prefix.analysis.analyse_declarations(nodes.data(), nodes.size());
            if (early)
                prefix.analysis.instantiate_so_far(true);
            prefix.analysis.note_prefix_end(prefix.tokens.made(), true);
            prefix.tokens.freeze(true);
            prefix.analysis.type_table.freeze(true);
            prefix.analysis.entity_table.freeze_details(true);
        });
    }
    ~PrefixUnit()
    {
        pp::pp_close(context);
    }

    /* a member with the text tail; check runs inside its analysis */
    template <class Check> void member(const char *tail, Check check)
    {
        Unit &prefix = *object;
        pp::Opts child_pp_opts{};
        child_pp_opts.main_src = tail;
        child_pp_opts.main_len = strlen(tail);
        child_pp_opts.main = "<child>";
        child_pp_opts.predef = "";
        child_pp_opts.cxx = 20;
        pp::Context *child_ctx = pp::pp_open(&child_pp_opts);
        VCHECK(child_ctx);
        OwnedObject<Unit> child_obj;
        Unit &child = *child_obj;
        child.files.share_from(prefix.files);
        /* a name keeps the number the prefix's tree and tables hold: a
           member that numbered them anew found none of its declarations
           (vbuild --shared-prefix) */
        VCHECK(prefix.files.identifiers.size() > 0);
        VCHECK(child.files.identifiers.size() ==
               prefix.files.identifiers.size());
        child.diagnostics.share_from(prefix.diagnostics);
        child.tokens.share_from(prefix.tokens);
        child.tokens.share_c_preprocessor(*child_ctx);
        child.tree.share_from(prefix.tree);
        child.names.share_from(prefix.names);
        child.parse.share_from(prefix.parse);
        sema::AnalysisBoundary::with(child.analysis, [&]() {
            child.analysis.share_from(prefix.analysis);
            child.tokens.resume();
            {
                SyntaxScope no_views(none_value);
                child.parse.translation_unit();
            }
            child.analysis.tree_grew();
            OwnedArray<NodeIndex> all;
            child.tree.declarations(&all);
            child.analysis.analyse_declarations(
                all.data() + nodes.size(),
                all.size() - nodes.size());
            child.analysis.end_translation_unit();
            check(child.analysis);
        });
        pp::pp_close(child_ctx);
    }
};

void test_prefix_copy_on_write()
{
    /* Prefix declares forward struct S; two children complete it differently. */
    PrefixUnit prefix("struct S;\n", false);
    sema::Class prefix_s = find_class_s((*prefix.object).analysis);
    auto run_child = [&](const char *tail, uint64_t expected_size) {
        prefix.member(tail, [&](SemanticAnalysis &) {
            VCHECK(prefix_s.complete());
            VCHECK(prefix_s.byte_size() == expected_size);
        });
    };

    run_child("struct S { int x; };\n", 4);
    run_child("struct S { double a, b; };\n", 16);

    /* Prefix itself must remain unchanged (still incomplete). */
    sema::AnalysisBoundary::with((*prefix.object).analysis,
                                 [&]() { VCHECK(!prefix_s.complete()); });
}

/* [temp.point]/7: a member's partial specialization asks for a compile
   without the prefix only when the prefix instantiated something it could
   have been the pattern of */
void test_prefix_later_partial_specialization()
{
    PrefixUnit prefix("template <class T> struct hash { int v; };\n"
                      "template <class T> struct format { int v; };\n"
                      "inline int use()\n"
                      "{\n"
                      "    hash<int> a;\n"
                      "    hash<int *> b;\n"
                      "    return sizeof a + sizeof b;\n"
                      "}\n",
                      true);
    auto changes = [&](const char *tail, bool expected) {
        prefix.member(tail, [&](SemanticAnalysis &analysis) {
            VCHECK(analysis.early_instantiation_changed() == expected);
        });
    };
    /* no specialization of another template, of another form, or of any */
    changes("template <class T> struct Mine {};\n"
            "template <class T> struct hash<Mine<T>> {};\n",
            false);
    changes("template <class T> struct hash<T &> {};\n", false);
    changes("template <class T> struct format<T *> {};\n", false);
    /* hash<int *> would have been this one's */
    changes("template <class T> struct hash<T *> {};\n", true);
}
#endif

void run_all()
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
    test_prefix_later_partial_specialization();
#endif

    printf("ambient-analysis-test: ok\n");
}

} // namespace
} // namespace cplusplus

int main()
{
    cplusplus::run_all();
    return 0;
}
