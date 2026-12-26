#include "vir-diff.h"
#include <algorithm>
#include <stdlib.h>
#include <string.h>

namespace vtest_suite
{

namespace
{

struct Lines {
    common::vector<const char *> start;
    common::vector<int> length; /* without the newline */
};

void split(const char *text, Lines *out)
{
    for (const char *at = text; *at;) {
        int n = static_cast<int>(strcspn(at, "\n"));
        out->start.push_back(at);
        out->length.push_back(n);
        at += n;
        if (*at == '\n')
            at++;
    }
}

bool same(const Lines &a, int i, const Lines &b, int j)
{
    return a.length[i] == b.length[j] &&
           !strncmp(a.start[i], b.start[j], static_cast<size_t>(a.length[i]));
}

bool marked(const Lines &l, int i)
{
    return l.length[i] > 0 && (l.start[i][0] == '-' || l.start[i][0] == '+');
}

void append(common::vector<char> *out, char marker, const char *text,
            int length)
{
    if (marker)
        out->push_back(marker);
    for (int k = 0; k < length; k++)
        out->push_back(text[k]);
    out->push_back('\n');
}

char *finish(common::vector<char> *out)
{
    out->push_back(0);
    return out->data();
}

} // namespace

bool vir_legacy_split(const char *text, char **input, char **expected,
                      char **error)
{
    const char *at = text;
    const char *found = nullptr;
    while ((at = strstr(at, "; ---\n"))) {
        if (at == text || at[-1] == '\n') {
            if (found) {
                *error = text_dup("more than one `; ---` line");
                return false;
            }
            found = at;
        }
        at += 6;
    }
    if (!found) {
        *error = text_dup("no `; ---` line");
        return false;
    }
    *input = text_format("%.*s", static_cast<int>(found - text), text);
    *expected = text_dup(found + 6);
    return true;
}

bool vir_diff_make(const char *input, const char *expected, char **diff,
                   char **error)
{
    Lines a, b;
    split(input, &a);
    split(expected, &b);
    for (int i = 0; i < std::ssize(a.start); i++)
        if (marked(a, i)) {
            *error = text_format("input line %d starts with a marker", i + 1);
            return false;
        }
    for (int j = 0; j < std::ssize(b.start); j++)
        if (marked(b, j)) {
            *error =
                text_format("expected line %d starts with a marker", j + 1);
            return false;
        }
    const int n = static_cast<int>(a.start.size()),
              m = static_cast<int>(b.start.size());
    /* the longest common subsequence, suffix lengths */
    int *lcs = static_cast<int *>(
        calloc(static_cast<size_t>((n + 1) * (m + 1)), sizeof(int)));
    auto at = [&](int i, int j) -> int & { return lcs[i * (m + 1) + j]; };
    for (int i = n - 1; i >= 0; i--)
        for (int j = m - 1; j >= 0; j--) {
            if (same(a, i, b, j))
                at(i, j) = at(i + 1, j + 1) + 1;
            else
                at(i, j) = std::max(at(i + 1, j), at(i, j + 1));
        }
    common::vector<char> out;
    int i = 0, j = 0;
    while (i < n || j < m) {
        if (i < n && j < m && same(a, i, b, j)) {
            append(&out, 0, a.start[i], a.length[i]);
            i++;
            j++;
        } else if (i < n && (j == m || at(i + 1, j) >= at(i, j + 1))) {
            append(&out, '-', a.start[i], a.length[i]);
            i++;
        } else {
            append(&out, '+', b.start[j], b.length[j]);
            j++;
        }
    }
    free(lcs);
    *diff = finish(&out);
    return true;
}

bool vir_diff_project(const char *diff, char **input, char **expected,
                      char **error)
{
    Lines l;
    split(diff, &l);
    common::vector<char> in, ex;
    for (int i = 0; i < std::ssize(l.start); i++) {
        const char *s = l.start[i];
        const int n = l.length[i];
        if (n > 0 && s[0] == '-')
            append(&in, 0, s + 1, n - 1);
        else if (n > 0 && s[0] == '+')
            append(&ex, 0, s + 1, n - 1);
        else {
            append(&in, 0, s, n);
            append(&ex, 0, s, n);
        }
    }
    if (l.start.empty()) {
        *error = text_dup("empty diff");
        return false;
    }
    *input = finish(&in);
    *expected = finish(&ex);
    return true;
}

} // namespace vtest_suite
