/*
 * vtest --check conditional-operator: the C++ front end written against the standard uses no conditional
 * operator (a ? b : c, GNU's a ?: b): if/else, a switch, a table or a named helper says the same more
 * plainly (doc/PLAN-cxx-spec.md, Conventions).  Every `?` in code (not in comments, string or character
 * literals) of src/frontend/cplusplus and src/include/frontend/cplusplus is reported.  The pre-commit hook
 * no-conditional-operator runs it on the staged files (was src/tools/check-no-conditional-operator.py).
 */
#include <array>
#include <stdio.h>
#include "source-check.h"

namespace vtest_check
{

namespace
{

constexpr std::array<const char *, 2> directories = {
    "src/frontend/cplusplus/", "src/include/frontend/cplusplus/"};
constexpr std::array<const char *, 2> suffixes = {".cpp", ".h"};

bool in_front_end(const char *path)
{
    bool found = false;
    for (const char *d : directories)
        found = found || starts_with(path, d);
    bool suffix = false;
    for (const char *s : suffixes)
        suffix = suffix || ends_with(path, s);
    return found && suffix;
}

int run_conditional_operator(Context &c)
{
    int bad = 0;
    for (int i = 0; i < std::ssize(c.tree); i++) {
        const SourceFile &f = c.tree[i];
        if (!in_front_end(f.path))
            continue;
        char *code = mask_code(f.text, f.size, ' ', 0, false);
        int line = 1;
        const char *end = code + f.size;
        const char *start = code;
        for (const char *p = code; p <= end; p++) {
            if (p < end && *p != '\n')
                continue;
            const char *mark = static_cast<const char *>(
                memchr(start, '?', static_cast<size_t>(p - start)));
            if (mark) {
                c.print("%s:%d: conditional operator", f.path, line);
                bad++;
            }
            line++;
            start = p + 1;
        }
        free(code);
    }
    return verdict(bad > 0);
}

Check conditional_operator = {
    .name = "conditional-operator",
    .about =
        "no ?: in the C++ front end (if/else, a switch, a table, a helper)",
    .run = run_conditional_operator};
CheckRegistration conditional_operator_registration(&conditional_operator);

} // namespace

} // namespace vtest_check
