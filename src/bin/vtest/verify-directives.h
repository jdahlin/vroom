#ifndef VCC_BIN_VTEST_VERIFY_DIRECTIVES_H
#define VCC_BIN_VTEST_VERIFY_DIRECTIVES_H
/*
 * What a test of clang's says of itself: the RUN lines, and the lines that its -verify directives
 * (`expected-error@-1 2 {{text}}`, a prefix per run) name.  Only which lines have an error is
 * read, not how many or what they say.
 */
#include "suite.h"

namespace vtest_suite
{

/* a run's -std= option when its last one is C++20 (-std=c++20 or -std=gnu++20), else null */
char *cxx20(const char *options);

/* the options of a RUN line that choose what is analysed and which warnings are errors, -I and
   -isystem with their directory as the next word */
char *defines_of(const char *options);

/* a C++20 run of a test */
struct TestRun {
    char *standard = nullptr; /* as cxx20 gives it */
    char *defines = nullptr;  /* as defines_of gives them */
    bool x86 = false;         /* for x86-64 Linux, else for arm64 Linux */
};

/* the C++20 runs SOURCE declares: its RUN lines in that language and `//% run -std=MODE`, which adds one for x86-64 to
   a test of clang's that has none; a source without either has one run.  Those that differ in nothing a run here
   looks at are one */
void runs_read(const char *source, common::vector<TestRun> *out);

/* what a test says of one line in one run */
enum class LineExpectation : uint8_t {
    Unknown, /* the run is not checked by -verify, or was not found */
    None,
    Some, /* an error */
    Any   /* "0+": it may have one */
};

struct VerifyLines {
    bool known = false;
    bool elsewhere = false; /* a directive names another file, or any line */
    common::vector<int> some, any;
    LineExpectation at(int line) const;
};

/* SOURCE's conditional directives, with what they may depend on (#define, #undef, #include), and a name after
   each: what is left of them after preprocessing tells which lines are active */
char *conditional_text(const char *source);

/* the lines SOURCE expects of its runs in STANDARD with DEFINES (as cxx20 and defines_of give them);
   PREPROCESSED: its conditional_text after preprocessing with the run's options */
void verify_lines_read(const char *source, const char *standard,
                       const char *defines, const char *preprocessed,
                       VerifyLines *out);

} // namespace vtest_suite
#endif
