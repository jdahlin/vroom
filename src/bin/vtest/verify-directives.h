#ifndef VCC_BIN_VTEST_VERIFY_DIRECTIVES_H
#define VCC_BIN_VTEST_VERIFY_DIRECTIVES_H
/*
 * What a test of clang's says of itself: the RUN lines, and the lines that its -verify directives
 * (`expected-error@-1 2 {{text}}`, a prefix per run) name.  Only which lines have a diagnostic is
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

/* what a test says of one line in one run */
enum class LineExpectation : uint8_t {
    Unknown, /* the run is not checked by -verify, or was not found */
    None,
    Some, /* an error, or a note */
    Any   /* "0+": it may have one */
};

struct VerifyLines {
    bool known = false;
    bool elsewhere = false; /* a directive names another file, or any line */
    common::vector<int> some, any;
    LineExpectation at(int line) const;
};

/* the lines SOURCE expects of its runs in STANDARD with DEFINES (as cxx20 and defines_of give them) */
void verify_lines_read(const char *source, const char *standard,
                       const char *defines, VerifyLines *out);

} // namespace vtest_suite
#endif
