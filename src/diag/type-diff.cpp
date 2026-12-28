/* The type diff: two types with the differing parts marked. */
module;

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/buffer.h"
#include "diag/diag.h"

module diag;

import :internal;

extern "C++" {

#define DIAG_COLOR_TYPE_OLD                                                    \
    "\033[0;1;32m" /* type diff: the part only the first type has */
#define DIAG_COLOR_TYPE_NEW "\033[0;1;35m" /* ... and the second */

namespace diag
{

/* ---------------- type diff (colour only) ---------------- */

/* the message with the parts in which its two quoted types differ highlighted
   (GCC 15's contrasting colours): the tokens of the first that are not in the
   second, and the other way round, after their common prefix and suffix */
void type_diff_render(common::Buffer *b, const diag::Record *d,
                      const char *plain)
{
    const char *m = d->msg, *q[4];
    int nq = 0;

    for (const char *x = m; *x && nq < 5; x++)
        if (*x == '\'') {
            if (nq == 4) {
                nq = 5;
                break;
            }
            q[nq++] = x;
        }
    if (nq != 4 || !d->fmt || !strstr(d->fmt, "'%s'") ||
        (!strstr(d->fmt, "type") && !strstr(d->fmt, "incompatible"))) {
        common::buffer_string_append(b, m);
        return;
    }
    {
        const char *a = q[0] + 1, *ae = q[1], *c = q[2] + 1, *ce = q[3];
        size_t pre = 0, suf = 0, na = static_cast<size_t>(ae - a),
               nc = static_cast<size_t>(ce - c);

        if (na == nc && !memcmp(a, c, na)) {
            common::buffer_string_append(b, m);
            return;
        }
        while (pre < na && pre < nc && a[pre] == c[pre])
            pre++;
        while (pre && (isalnum(static_cast<unsigned char>(a[pre - 1])) ||
                       a[pre - 1] == '_')) /* whole words */
            pre--;
        while (suf < na - pre && suf < nc - pre &&
               a[na - 1 - suf] == c[nc - 1 - suf])
            suf++;
        while (suf && (isalnum(static_cast<unsigned char>(a[na - suf])) ||
                       a[na - suf] == '_'))
            suf--;
        common::buffer_append(b, m, static_cast<size_t>(a - m) + pre);
        common::buffer_string_append(b, DIAG_COLOR_TYPE_OLD);
        common::buffer_append(b, a + pre, na - pre - suf);
        common::buffer_string_append(b, plain);
        common::buffer_append(b, a + na - suf,
                              static_cast<size_t>(c - (a + na - suf)) + pre);
        common::buffer_string_append(b, DIAG_COLOR_TYPE_NEW);
        common::buffer_append(b, c + pre, nc - pre - suf);
        common::buffer_string_append(b, plain);
        common::buffer_string_append(b, c + nc - suf);
    }
}

} // namespace diag

} // extern "C++"
