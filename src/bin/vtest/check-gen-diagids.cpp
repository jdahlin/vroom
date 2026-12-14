/*
 * vtest check gen-diagids: src/diag/diagnostic-ids.inc is well formed, without clang.
 *
 * The table is checked in: DID(name, class, group) rows for the ids and DFMT("format", id) rows
 * for the formats the compiler's diagnostic calls pass, both sorted by strcmp (diag/record.cpp
 * binary-searches them).  This check holds what needs no clang: the DIDs are sorted and unique;
 * the DFMTs (escapes decoded) are sorted and unique.  Regenerating the table after a change
 * to the messages (or to clang's) is src/tools/gen-diagids.py, which reads clang's
 * Diagnostic*.td (bench/clangdiag.py fetch) and the sources (bench/vcc-diagcov.py).
 */
#include <stdio.h>
#include "source-check.h"

namespace vtest_check
{

namespace
{

struct FormatRow {
    char *text = nullptr;
    char *id = nullptr;
    int line = 0;
};

char *copy_n(const char *s, size_t n)
{
    char *r = static_cast<char *>(malloc(n + 1));
    memcpy(r, s, n);
    r[n] = 0;
    return r;
}

int run_diagids(Context &c)
{
    size_t length = 0;
    char *text =
        vtest_suite::file_text(c.path("src/diag/diagnostic-ids.inc"), &length);
    if (!text) {
        c.print("gen-diagids: cannot read src/diag/diagnostic-ids.inc");
        return 1;
    }
    Array<char *> ids;
    Array<int> id_lines;
    Array<FormatRow> formats;
    int line = 0;
    for (const char *p = text; *p;) {
        line++;
        const char *e = strchr(p, '\n');
        size_t n = strlen(p);
        if (e)
            n = static_cast<size_t>(e - p);
        if (!strncmp(p, "DID(", 4)) {
            const char *end = p + 4;
            while (end < p + n && *end != ',')
                end++;
            ids.add() = copy_n(p + 4, static_cast<size_t>(end - p - 4));
            id_lines.add() = line;
        } else if (!strncmp(p, "DFMT(\"", 6)) {
            const char *s = p + 6;
            const char *q = s;
            while (q < p + n && *q != '"') {
                if (*q == '\\')
                    q++;
                q++;
            }
            const char *after = q + 1;
            while (after < p + n && (*after == ',' || *after == ' '))
                after++;
            const char *close = p + n;
            while (close > after && *(close - 1) != ')')
                close--;
            FormatRow &r = formats.add();
            r.text = copy_n(s, static_cast<size_t>(q - s));
            size_t k = 0;
            for (size_t m = 0; r.text[m]; m++) {
                if (r.text[m] == '\\' && r.text[m + 1])
                    m++;
                r.text[k++] = r.text[m];
            }
            r.text[k] = 0;
            r.id = copy_n(after, static_cast<size_t>(close - 1 - after));
            r.line = line;
        }
        if (!e)
            break;
        p = e + 1;
    }
    int bad = 0;
    for (int i = 1; i < ids.n; i++) {
        int cmp = strcmp(ids[i - 1], ids[i]);
        if (cmp == 0) {
            c.print("src/diag/diagnostic-ids.inc:%d: DID(%s) is a duplicate",
                    id_lines[i], ids[i]);
            bad++;
        } else if (cmp > 0) {
            c.print("src/diag/diagnostic-ids.inc:%d: DID(%s) is out of order",
                    id_lines[i], ids[i]);
            bad++;
        }
    }
    for (int i = 0; i < formats.n; i++) {
        FormatRow r = formats[i];
        if (i) {
            int cmp = strcmp(formats[i - 1].text, r.text);
            if (cmp == 0) {
                c.print("src/diag/diagnostic-ids.inc:%d: DFMT is a duplicate",
                        r.line);
                bad++;
            } else if (cmp > 0) {
                c.print("src/diag/diagnostic-ids.inc:%d: DFMT is out of order",
                        r.line);
                bad++;
            }
        }
    }
    if (bad)
        return 1;
    return 0;
}

Check gen_diagids = {
    .name = "gen-diagids",
    .about = "diagnostic-ids.inc: sorted, unique, formats sorted and unique",
    .run = run_diagids,
    .in_all = false};
CheckRegistration gen_diagids_registration(&gen_diagids);

} // namespace

} // namespace vtest_check
