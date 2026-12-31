#ifndef VCC_BIN_VTEST_GCC_DIRECTIVES_H
#define VCC_BIN_VTEST_GCC_DIRECTIVES_H
/*
 * A conservative DejaGnu subset for x86-64 Linux: the dg- directives of a GCC test, read as Tcl lists
 * (no Tcl runs), selectors with three values (an unknown predicate stays unknown, also under
 * negation), and what a directive means for a test of one action.  Anything not understood is a
 * reason, and the test is not collected: no guess about GCC's other targets' predicates.
 */
#include "suite.h"

namespace vtest_suite
{

/* a Tcl word: text, or a braced list of words */
struct Word {
    char *text = nullptr;
    bool is_list = false;
    common::vector<Word> kids;
};

enum class Tri { No, Yes, Unknown };

/* the dg- directives of SOURCE, one per line, each a list of words; false: multiline or several on a line */
bool dg_directives(const char *source, common::vector<Word> *out);

struct DgConfiguration {
    const char *action =
        nullptr; /* compile, assemble, link, run; null: not supported */
    common::vector<char *> flags;
    common::vector<char *> companions;
    const char *reason = nullptr; /* why not (static text) */
    char *reason_text = nullptr;
};

/* the action, flags (the suite's defaults first unless dg-options replaces them) and companion sources */
void dg_configure(const char *source, bool torture, DgConfiguration *out,
                  const char *default_action = "compile");

/* directives of a legacy NAME.x script (the builtins'): its flags; null if it uses anything else */
const char *dg_legacy_options(const char *path, const char *opt,
                              common::vector<char *> *flags, bool *present);

/* whether `flag`, of a GCC test, is an option (or names an arm64 processor) clang's driver does not take, which v++ refuses as clang
   does: the test is run without it, as most say how GCC's passes run */
bool is_gcc_option(const char *flag);

/* whether an applicable dg-options replaces the suite's default options */
bool dg_replaces_default_options(const char *source);

} // namespace vtest_suite
#endif
