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
/* -fwasm-exceptions on a wasm target (--target), nothing elsewhere */
void wasm_target_flags(const Host &h, common::vector<char *> *flags);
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

/* clang's include directory (of LLVM 23), or null */
char *clang_resource_find();
/* libc++'s headers, of LLVM 23: Debian's, else Homebrew's */
const char *libcxx_headers();

/* a fetched test's own copy in src/test/SUITE, if it has one, else PATH: tests that are not ours are not
   edited where they were fetched, so one that is known to fail is copied, and the copy says why */
char *marked_copy(const Host &h, const char *suite, const char *relative,
                  char *path);

char *work_directory(const Host &h);

/* vcc-require: program=process (the only requirement; another key or value ends collection with exit 2), vcc-stdin: TEXT (\\n and \\t escapes), vcc-args: WORDS, vcc-timeout: SECONDS (times case.timeout-scale) */
void case_settings_read(Case *c, const char *source);

/* one native test: the shared flags, FLAGS (the test's own), the vflags, the source, the runtime */
Case &native_case_add(const Host &h, const Options &o, Collected *out,
                      const char *suite, const char *name, const char *path,
                      const common::vector<char *> &flags_in, bool hosted,
                      bool plain_ok = false,
                      const common::vector<char *> *companions = nullptr,
                      bool lenient = true);

} // namespace vtest_suite
#endif
