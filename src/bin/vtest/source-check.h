/*
 * vtest check: the source checks, one process.
 *
 *   vtest --check NAME [--check] [--bless] [--list] [-v] [--root DIR] [FILE...]
 *   vtest --check NAME --selftest      the check over src/test/check/NAME/tree must print
 *                                    src/test/check/NAME/expected.txt (first line: exit CODE)
 *   vtest --check all                  every check (as CI runs them), one line of time each
 *
 * The tree under ROOT/src is read once and shared by the checks; a check scans the
 * text by hand (no regular expressions) and prints `file:line: message`.  A baseline is
 * the data file ROOT/src/scripts/NAME.baseline.  ROOT: --root, $VTEST_ROOT, else the current
 * directory.  A check is one self-registering file.
 */
#ifndef VCC_BIN_VTEST_SOURCE_CHECK_H
#define VCC_BIN_VTEST_SOURCE_CHECK_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/attributes.h"
#include "common/span.h"
#include "suite.h"

namespace vtest_check
{

struct SourceFile {
    char *path = nullptr; /* relative to the root: src/frontend/x.cpp */
    char *text = nullptr; /* NUL after its size bytes */
    size_t size = 0;
};

struct Context {
    const char *root = ".";
    bool check = false, bless = false, list = false, verbose = false;
    bool report = false;
    bool partial = false; /* a selftest's tree: most files are not there */
    int jobs = 0;
    const char *checks = nullptr; /* --checks A,B: only these (lint) */
    int lines = 0; /* --lines N: a check's own threshold; 0: its default */
    common::vector<char *> files; /* the FILE arguments, relative to the root */
    common::vector<SourceFile> tree;
    common::Buffer out =
        {}; /* what the check printed: print() ends each line */
    VFORMAT(2, 3) void print(const char *format, ...);
    char *path(const char *relative) const; /* malloc'ed root/relative */
};

struct Check {
    const char *name = nullptr;
    const char *about = nullptr;
    int (*run)(Context &) = nullptr;
    bool in_all = true;
    Check *next = nullptr;
};

struct CheckRegistration {
    explicit CheckRegistration(Check *check);
};

/* the files of the tree in os.walk order (a directory's files sorted, then its sub-directories),
   not under one of the SKIP prefixes ("src/test/", or one file's path), ending in one of SUFFIXES */
struct Selection {
    const char *prefix = "src/"; /* only paths that start with it */
    const char *const *suffixes = nullptr;
    size_t suffix_count = 0;
    const char *const *skips = nullptr;
    size_t skip_count = 0;
};
bool selected(const Selection &s, const char *path);

bool starts_with(const char *text, const char *prefix);
bool ends_with(const char *text, const char *suffix);
/* the baseline: lines (without '\n'), '#' lines and empty ones left out; null when absent */
bool baseline_read(const Context &c, const char *name,
                   common::vector<char *> *lines);

/* the exit status of a check that failed or not */
inline int verdict(bool failed)
{
    if (failed)
        return 1;
    return 0;
}
inline bool is_word(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}
inline bool is_space(char c) /* Python's \s over ASCII */
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' ||
           c == '\v';
}
inline const char *skip_space(const char *p, const char *end)
{
    while (p < end && is_space(*p))
        p++;
    return p;
}
/* the word [p, p+length) is exactly WORD */
inline bool word_is(const char *p, size_t length, const char *word)
{
    return strlen(word) == length && !memcmp(p, word, length);
}
/* the end of the word that starts at p */
inline const char *word_end(const char *p, const char *end)
{
    while (p < end && is_word(*p))
        p++;
    return p;
}

/* a copy of the n bytes with comments and string and character literals overwritten by FILL
   (newlines kept); a character literal needs MIN_CHAR_LENGTH characters (the regular
   expression's `*` or `+`); with PREPROCESSOR a #line (backslash continued) goes too */
char *mask_code(const char *text, size_t n, char fill, int min_char_length,
                bool preprocessor);

/* the line of a position, for positions that only grow */
struct LineCounter {
    const char *text = nullptr;
    size_t position = 0;
    int line = 1;
    int at(size_t p);
};

/*
 * What the tree has one of, in common/: the places where src/'s code (tests,
 * headers for users, the runtime and third-party code left out) writes it by
 * hand.  A file that has to is an Exception: with more places than its row says
 * they are refused, with fewer the row is.
 */
struct Exception {
    const char *path;
    int places;
    const char *why;
};
struct ForbiddenCode {
    const char *name = nullptr;   /* the check's */
    const char *source = nullptr; /* the file of its rows */
    const char *header = nullptr; /* the one place that may */
    const char *what = nullptr;   /* "3 WHAT: INSTEAD" ends the report */
    const char *instead = nullptr;
    common::VspanRange<const Exception> exceptions;
    /* the places in the code [text, end), comments and literals blank */
    void (*find)(const char *text, const char *end,
                 common::vector<size_t> *places) = nullptr;
};
int refuse_code(Context &c, const ForbiddenCode &rule);

int check_main(int argc, char **argv);

} // namespace vtest_check

#endif
