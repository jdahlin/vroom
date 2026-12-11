/* Applying fix-its to files (--fix) and the unified diff of the change. */
#include <algorithm>
#include <array>
#include "port/fd.h"
#include "common/literal.h"
#include "../frontend/pp/pp-internal.h"
#include "common/buffer.h"
#include <ctype.h>
#include <dlfcn.h>
#include <errno.h>

namespace pp
{

/* ---------------- fix-its applied: -fdiagnostics-generate-patch, --fix ---------------- */

struct DiagFixitEdit {
    const lex::File *f;
    uint32_t b, e, seq;
    const char *s;
};

struct DiagFixitEditList {
    DiagFixitEdit *v;
    uint32_t n, cap;
};

static void diag_fixit_edit_add(const pp::Context *p, DiagFixitEditList *x,
                                const pp::DiagRecord *d, bool machine)
{
    for (uint32_t i = 0; i < d->nfix; i++) {
        const pp::DiagRecordFixit *k = &d->fix[i];
        const pp::FileEntry *f;

        if ((machine && k->app != pp::DiagApplicabilityMachine) ||
            !pp::location_is_valid(p, k->b, &f) || f->is_system ||
            k->e < k->b || k->e - f->location_base > f->lex_file->size ||
            !f->lex_file->path)
            continue;
        if (x->n == x->cap)
            x->v = static_cast<DiagFixitEdit *>(realloc(
                x->v, (x->cap = x->cap ? x->cap * 2 : 64) * sizeof(*x->v)));
        x->v[x->n] =
            VCC_LITERAL(DiagFixitEdit, f->lex_file, k->b - f->location_base,
                        k->e - f->location_base, x->n, k->s);
        x->n++;
    }
}

/* whether x sorts before y: by file, range, then the order of adding */
static bool diag_fixit_edit_before(const DiagFixitEdit &x,
                                   const DiagFixitEdit &y)
{
    if (x.f != y.f)
        return x.f < y.f;
    if (x.b != y.b)
        return x.b < y.b;
    if (x.e != y.e)
        return x.e < y.e;
    return x.seq < y.seq;
}

/* every record's fix-its (machine: only machine-applicable ones, notes' too; else a
   record's own, or when it has none its first note's, the safest first: D6), sorted by
   file and offset; an edit that overlaps one before it, or repeats it, is left out */
static void diag_fixit_edits_collect(const pp::Context *p, DiagFixitEditList *x,
                                     bool machine)
{
    uint32_t k = 0;

    for (const pp::DiagRecord *d = p->diagnostic_head; d; d = d->next) {
        diag_fixit_edit_add(p, x, d, machine);
        for (const pp::DiagRecord *c = d->kids; c; c = c->next)
            if (machine) {
                diag_fixit_edit_add(p, x, c, true);
            } else if (!d->nfix && c->nfix) {
                diag_fixit_edit_add(p, x, c, false);
                break;
            }
    }
    if (x->n)
        std::sort(x->v, x->v + x->n, diag_fixit_edit_before);
    for (uint32_t i = 0; i < x->n; i++) {
        const DiagFixitEdit *a = &x->v[i], *l = k ? &x->v[k - 1] : nullptr;

        if (l && l->f == a->f &&
            (a->b < l->e || (a->b == l->b && a->e == l->e &&
                             (a->b != a->e || !strcmp(a->s, l->s)))))
            continue;
        x->v[k++] = *a;
    }
    x->n = k;
}

/* src[lo, hi) with the edits v[0, n) (inside it) applied */
static void fix_apply(common::Buffer *o, const char *src, uint32_t lo,
                      uint32_t hi, const DiagFixitEdit *v, uint32_t n)
{
    uint32_t at = lo;

    for (uint32_t i = 0; i < n; i++) {
        common::buffer_append(o, src + at, v[i].b - at);
        common::buffer_string_append(o, v[i].s);
        at = v[i].e;
    }
    common::buffer_append(o, src + at, hi - at);
}

static uint32_t line_of(const char *s, uint32_t off) /* 1-based */
{
    uint32_t n = 1;

    for (uint32_t i = 0; i < off; i++)
        n += s[i] == '\n';
    return n;
}

static uint32_t
diag_fixit_line_offset(const char *s, uint32_t size,
                       uint32_t line) /* offset of line (1-based), or size */
{
    uint32_t i = 0;

    for (uint32_t l = 1; l < line && i < size; i++)
        l += s[i] == '\n';
    return i;
}

/* the text's lines, each prefixed by c ('-', '+', ' ') */
static uint32_t diag_fixit_patch_lines_append(common::Buffer *b, char c,
                                              const char *s, uint32_t n)
{
    uint32_t k = 0;

    for (uint32_t i = 0; i < n;) {
        uint32_t j = i;

        while (j < n && s[j] != '\n')
            j++;
        common::buffer_append(b, &c, 1);
        common::buffer_append(b, s + i, j - i);
        const char *selected;
        if (j < n) {
            selected = "\n";
        } else {
            selected = "\n\\ No newline at end of file\n";
        }
        common::buffer_string_append(b, selected);
        i = j + 1, k++;
    }
    return k;
}

static uint32_t nlines(const char *s, uint32_t n)
{
    uint32_t k = 0;

    for (uint32_t i = 0; i < n; i++)
        k += s[i] == '\n';
    return k + (n && s[n - 1] != '\n');
}

/* a unified diff of one file's edits v[0, n), 3 lines of context (GCC's -fdiagnostics-generate-patch):
   edits on the same or adjacent lines are one block of - and + lines, blocks less than 7 lines
   apart one hunk */
static void diag_fixit_patch_format(common::Buffer *b, const lex::File *f,
                                    const DiagFixitEdit *v, uint32_t n)
{
    const char *s = f->src;
    uint32_t total = nlines(s, f->size);
    int32_t delta = 0;

    common::buffer_format_append(b, "--- %s\n+++ %s\n", f->path, f->path);
    for (uint32_t i = 0; i < n;) {
        uint32_t c1 = line_of(s, v[i].b), c2, prev = 0, no = 0, nn = 0;
        common::Buffer h = {.p = nullptr};

        if (c1 > 3) {
            c1 = c1 - 3;
        } else {
            c1 = 1;
        }
        for (;;) { /* the blocks of one hunk */
            uint32_t j = i + 1, l1 = line_of(s, v[i].b),
                     l2 = line_of(s, v[i].e), mb, me, k;
            common::Buffer mid = {.p = nullptr};

            while (j < n && line_of(s, v[j].b) <= l2 + 1) {
                uint32_t le = line_of(s, v[j].e);

                l2 = le > l2 ? le : l2, j++;
            }
            uint32_t line;
            if (prev) {
                line = prev + 1;
            } else {
                line = c1;
            }
            mb = diag_fixit_line_offset(
                s, f->size, line); /* context since the last block */
            me = diag_fixit_line_offset(s, f->size, l1);
            no += k = diag_fixit_patch_lines_append(&h, ' ', s + mb, me - mb),
                  nn += k;
            mb = me, me = diag_fixit_line_offset(s, f->size, l2 + 1);
            fix_apply(&mid, s, mb, me, v + i, j - i);
            no += diag_fixit_patch_lines_append(&h, '-', s + mb, me - mb);
            const char *selected;
            if (mid.p) {
                selected = mid.p;
            } else {
                selected = "";
            }
            nn += diag_fixit_patch_lines_append(&h, '+', selected,
                                                static_cast<uint32_t>(mid.n));
            free(mid.p);
            prev = l2, i = j;
            if (i >= n || line_of(s, v[i].b) > prev + 7)
                break;
        }
        if (prev + 3 < total) {
            c2 = prev + 3;
        } else {
            c2 = total;
        }
        {
            uint32_t mb = diag_fixit_line_offset(s, f->size, prev + 1),
                     me = diag_fixit_line_offset(s, f->size, c2 + 1), k;

            no += k = diag_fixit_patch_lines_append(&h, ' ', s + mb, me - mb),
                  nn += k;
        }
        common::buffer_format_append(
            b, "@@ -%u,%u +%u,%u @@\n", c1, no,
            static_cast<uint32_t>(static_cast<int32_t>(c1) + delta), nn);
        common::buffer_append(b, h.p, h.n);
        delta += static_cast<int32_t>(nn) - static_cast<int32_t>(no);
        free(h.p);
    }
}

/* --fix: each file's machine-applicable edits written back (a new file renamed over it) */
static void diag_fixit_file_write(pp::Context *p, int fd, const lex::File *f,
                                  const DiagFixitEdit *v, uint32_t n)
{
    std::array<char, 4096> path;
    std::array<char, 4200> tmp;
    const char *fp = f->path;
    common::Buffer o = {.p = nullptr};
    port::FileStat st;
    int out;

    if (fp[0] != '/' && p->options->cwd)
        snprintf(path.data(), sizeof(path), "%s/%s", p->options->cwd, fp),
            fp = path.data();
    fix_apply(&o, f->src, 0, f->size, v, n);
    snprintf(tmp.data(), sizeof(tmp), "%s.vcc-fix.%d", fp, port::process_id());
    if ((out = port::fd_open(
             tmp.data(), port::OPEN_WRITE | port::OPEN_CREATE | port::OPEN_EXCL,
             0644)) < 0) {
        port::fd_printf(fd, "vcc: error: cannot write '%s': %s\n", tmp.data(),
                        strerror(errno));
        free(o.p);
        return;
    }
    if (!port::path_stat(fp, &st))
        (void)fchmod(out, st.st_mode & 07777);
    if (port::fd_write(out, o.p ? o.p : "", o.n) !=
            static_cast<ptrdiff_t>(o.n) ||
        port::fd_close(out) || rename(tmp.data(), fp)) {
        port::fd_printf(fd, "vcc: error: cannot write '%s': %s\n", fp,
                        strerror(errno));
        port::path_remove(tmp.data());
    } else {
        const char *selected;
        if (n > 1) {
            selected = "s";
        } else {
            selected = "";
        }
        port::fd_printf(fd, "%s: note: applied %u fix-it%s\n", f->path, n,
                        selected);
    }
    free(o.p);
}

VPRIV void diag_fixit_output(pp::Context *p)
{
    int fd;
    if (p->options->errfd) {
        fd = p->options->errfd;
    } else {
        fd = 2;
    }

    for (int machine = 0; machine < 2; machine++) {
        DiagFixitEditList x = {.v = nullptr};
        common::Buffer b = {.p = nullptr};

        if (!(machine ? p->options->fix_apply : p->options->diag_patch))
            continue;
        diag_fixit_edits_collect(p, &x, machine);
        for (uint32_t i = 0; i < x.n;) {
            uint32_t j = i;

            while (j < x.n && x.v[j].f == x.v[i].f)
                j++;
            if (machine)
                diag_fixit_file_write(p, fd, x.v[i].f, x.v + i, j - i);
            else
                diag_fixit_patch_format(&b, x.v[i].f, x.v + i, j - i);
            i = j;
        }
        if (b.n)
            (void)!port::fd_write(fd, b.p, b.n);
        free(b.p), free(x.v);
    }
}

} // namespace pp
