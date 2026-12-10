/* Glob matching for input section patterns. */

#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

/* ---------------- glob matching ---------------- */

VPRIV bool glob_match(const char *p, const char *s)
{
    const char *star_p = nullptr, *star_s = nullptr;
    while (*s) {
        if (*p == '*') {
            star_p = ++p;
            star_s = s;
            continue;
        }
        if (*p == '[') {
            const char *q = p + 1;
            bool neg = false, ok = false;
            if (*q == '^' || *q == '!') {
                neg = true;
                q++;
            }
            const char *start = q;
            while (*q && (*q != ']' || q == start)) {
                if (q[1] == '-' && q[2] && q[2] != ']') {
                    if (static_cast<unsigned char>(*s) >=
                            static_cast<unsigned char>(q[0]) &&
                        static_cast<unsigned char>(*s) <=
                            static_cast<unsigned char>(q[2]))
                        ok = true;
                    q += 3;
                } else {
                    if (*q == *s)
                        ok = true;
                    q++;
                }
            }
            if (*q == ']' && ok != neg) {
                p = q + 1;
                s++;
                continue;
            }
        } else if (*p == '?' || (*p && *p == *s)) {
            if (*p == '\\' && p[1]) {
            }
            p++;
            s++;
            continue;
        }
        if (!star_p)
            return false;
        p = star_p;
        s = ++star_s;
    }
    while (*p == '*')
        p++;
    return !*p;
}

VPRIV bool pattern_match(const ld::Pattern *p, const char *name)
{
    for (const auto *glob : common::vspan(p->globs, p->glob_count))
        if (ld::glob_match(glob, name))
            return true;
    return false;
}

} // namespace ld
