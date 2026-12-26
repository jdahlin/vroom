#ifndef VCC_BIN_VTEST_COLLECT_H
#define VCC_BIN_VTEST_COLLECT_H
#include "suite.h"

namespace vtest_suite
{
char *directive_text(const char *source, const char *directive);
void run_flag_words(const char *source, const char *path,
                    common::vector<char *> *flags);
void directive_words(const char *source, const char *directive,
                     common::vector<char *> *flags);
void words_add(char **list_flags, int *count, const char *text);
int directory_names(const char *dir, const char *suffix, char ***names);
/* the flags every C++ program of src/test/cxx/run is compiled with (suite-cxx-run.cpp) */
void cxx_run_flags(const Host &h, const Options &o, bool hosted,
                   common::vector<char *> *flags);
void c_native_flags(const Host &h, const Options &o,
                    common::vector<char *> *flags, bool hosted,
                    bool lenient = true, bool run = true);
/* (run: the program runs on this host, so Windows compiles it for its own target; false: code generation for Linux) */
void runtime_source_add(const Host &h, Case *c);
/* the C++ support of src/test/rt/cxx-native.c, compiled into the program (suite-cxx-run.cpp) */
void cxx_runtime_add_to(const Host &h, Case *c);

/* gcc.dg's dg-options / dg-additional-options that apply here, as flags */
void dg_flags_add(const char *source, common::vector<char *> *flags);
/* the dg options the inline and alias suites keep: what clang-style compilers understand too */
bool inline_flag_wanted(const char *flag);

/* the directives of a test's source; false when one drops it here (recorded with its reason).  An
   error in them ends the collection */
class Collector;
bool source_directives(const Host &h, const Options &o, Collector &collector,
                       const char *name, const char *path, const char *source,
                       struct DirectiveSpec *spec);

/* a suite's skip table, NAME TAB drop|xfail|xfail@STAGE TAB REASON per line (# comments): next to its tests; xfail@STAGE (compile, link, load, exit, output, symbols, signal, timeout) covers a failure at that stage only */
struct SkipEntry {
    char *name = nullptr;
    char *verb = nullptr;
    char *why = nullptr;
};
void skip_table_read(const char *path, common::vector<SkipEntry> *table);
const SkipEntry *skip_find(common::vector<SkipEntry> &table, const char *name);

char *work_directory(const Host &h);

/* vcc-require: program=process (the only requirement; another key or value ends collection with exit 2), vcc-stdin: TEXT (\\n and \\t escapes), vcc-args: WORDS, vcc-timeout: SECONDS (scaled by VCC_TIMEOUT_SCALE) */
void case_settings_read(Case *c, const char *source);

/* one native test: the shared flags, FLAGS (the test's own), the vflags, the source, the runtime */
Case &native_case_add(const Host &h, const Options &o, Collected *out,
                      const char *suite, const char *name, const char *path,
                      const common::vector<char *> &flags_in, bool hosted,
                      bool plain_ok = false,
                      const common::vector<char *> *companions = nullptr,
                      bool lenient = true);
/* the case for NAME applying the skip table (a drop is recorded, null; xfail marks the case) */
Case *table_case_add(const Host &h, const Options &o, Collected *out,
                     common::vector<SkipEntry> &table, const char *suite,
                     const char *name, const char *path,
                     const common::vector<char *> &flags,
                     bool plain_ok = false);

} // namespace vtest_suite
#endif
