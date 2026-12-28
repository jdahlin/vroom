/* Glob matching for input section patterns. */
module;

#include <stdlib.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* ---------------- glob matching ---------------- */

bool glob_match(const char *p, const char *s)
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

bool pattern_match(const ld::Pattern *p, const char *name)
{
    for (const auto *glob : common::vspan(p->globs, p->glob_count))
        if (ld::glob_match(glob, name))
            return true;
    return false;
}

/* ---------------- names of version scripts and dynamic lists ------------- */

void pattern_subject_set(ld::PatternSubject *subject, const char *name)
{
    subject->name = name;
    subject->demangled = false;
}

void pattern_subject_free(ld::PatternSubject *subject)
{
    free(subject->cxx_name.p);
    common::itanium_demangler_free(subject->demangler);
}

bool name_pattern_match(const ld::NamePattern &pattern,
                        ld::PatternSubject *subject)
{
    const char *name = subject->name;
    if (pattern.cxx) {
        if (!subject->demangled) {
            if (!subject->demangler)
                subject->demangler = common::itanium_demangler_new();
            subject->demangled = true;
            subject->cxx_name.n = 0;
            /* (a name that is not C++'s is matched as it is) */
            if (!common::itanium_demangle(subject->demangler, name,
                                          &subject->cxx_name))
                common::buffer_string_append(&subject->cxx_name, name);
        }
        name = subject->cxx_name.p;
    }
    if (pattern.kind == ld::NameKind::Exact)
        return !strcmp(pattern.text, name);
    return ld::glob_match(pattern.text, name);
}

} // namespace ld

} // extern "C++"
