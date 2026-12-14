/*
 * A small backtracking regular expression (re.search's subset the checks of vtest's suites use):
 * literals, `.`, classes `[a-z]` `[^...]`, `\d \D \s \S \w \W \b` and escaped literals, groups `( )` `(?: )`,
 * lookahead `(?! )` `(?= )`, back references `\1`, `|`, `* + ? {m,n}` (greedy), `^` and `$`.  The C++ library has an engine too, but it allocates and is banned.
 */
#ifndef VCC_BIN_VTEST_REGEX_H
#define VCC_BIN_VTEST_REGEX_H

#include <array>
#include <stddef.h>

namespace vtest_suite
{

struct Regex;
/* where a match is: its bytes and the groups' (a group that did not take part: begin = end = 0) */
struct Match {
    size_t begin = 0, end = 0;
    std::array<size_t, 10> group_begin = {}, group_end = {};
};
/* null with *why on a pattern it does not read */
Regex *regex_compile(const char *pattern, const char **why);
/* does the pattern match anywhere in text[0..length) */
bool regex_search(const Regex *r, const char *text, size_t length);
/* the first match at or after offset from */
bool regex_find(const Regex *r, const char *text, size_t length, size_t from,
                Match *m);
/* does it match from the start of text (re.match) */
bool regex_match(const Regex *r, const char *text, size_t length);

} // namespace vtest_suite

#endif
