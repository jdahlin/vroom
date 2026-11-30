/*
 * vccd's diagnostics across a build (PLAN-diag.md D7).
 *
 * Each compile job vccd runs has a diag_sink.  At the end of the TU pp hands it
 * every top-level record as a JSON line; the store keeps them by source file,
 * so a TU compiled again replaces exactly its own set (an editor or LSP asks
 * with `vcc --vccd-diagnostics=json`, a person with `=summary`: counts by
 * flag and by file).  With VCC_DIAG_DEDUP=1 in the client's environment a
 * warning from a header that another TU of the same build (make's process
 * group) printed is left out and counted: the kernel prints the same header
 * warning once per TU that includes it.
 *
 * One mutex: the store is touched only by jobs that have diagnostics (the
 * records) and by dedup lookups, both rare next to a compile.
 */
#include "common/attributes.h"
#include "common/literal.h"
#include "diagnostics-store.h"
#include "common/scoped-cleanup.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "common/span.h"

struct vccd_diagnostics_record {
    unsigned char level;
    const char *flag,
        *path; /* interned (vccd_diagnostics_interned_string): never freed */
};

/* JSON kept: at most this many records per TU and bytes in all (a -pedantic kernel
   build has 1.2 million records); past it a TU keeps counts and an "omitted" line */
#define VCCD_DIAGNOSTICS_UNIT_JSON_MAX 500
#define VCCD_DIAGNOSTICS_JSON_BUDGET (64u << 20)

struct vccd_diagnostics_unit {
    struct vccd_diagnostics_unit *next;
    char *unit_path, *json;
    size_t json_length;
    struct vccd_diagnostics_record *records;
    unsigned record_count;
};

struct vccd_diagnostics_interned_string {
    struct vccd_diagnostics_interned_string *next;
};

static inline char *
vccd_diagnostics_string_text(vccd_diagnostics_interned_string *p)
{
    return reinterpret_cast<char *>(p + 1);
}

#define VCCD_DIAGNOSTICS_BUCKETS 4096

static pthread_mutex_t vccd_diagnostics_lock = PTHREAD_MUTEX_INITIALIZER;
static vccd_diagnostics_unit
    *vccd_diagnostics_unit_buckets[VCCD_DIAGNOSTICS_BUCKETS];
static uint64_t
    *vccd_diagnostics_dedup_keys; /* dedup keys of this build (0: empty slot) */
static size_t vccd_diagnostics_dedup_capacity, vccd_diagnostics_dedup_count;
static unsigned long vccd_diagnostics_duplicate_count;
static size_t vccd_diagnostics_json_bytes; /* in all tents */
static vccd_diagnostics_interned_string *vccd_diagnostics_string_buckets[1024];

static void *vccd_diagnostics_realloc(void *p, size_t n)
{
    p = realloc(p, n);
    if (!p) {
        fputs("vccd: out of memory\n", stderr);
        abort();
    }
    return p;
}

static char *vccd_diagnostics_strdup(const char *s)
{
    return s ? strcpy(static_cast<char *>(
                          vccd_diagnostics_realloc(nullptr, strlen(s) + 1)),
                      s)
             : nullptr;
}

static uint32_t vccd_diagnostics_string_hash(const char *s)
{
    uint32_t h = 2166136261u;

    while (*s)
        h = (h ^ static_cast<unsigned char>(*s++)) * 16777619u;
    return h;
}

/* under dmu: s (a file's path without "/./": an include "./h.h"), kept for good */
static const char *vccd_diagnostics_string_intern(const char *s, bool path)
{
    char tmp[4096];
    uint32_t h;
    vccd_diagnostics_interned_string *e;

    if (!s)
        return nullptr;
    if (path && strstr(s, "/./") && strlen(s) < sizeof tmp) {
        char *w = tmp;

        for (const char *r = s; *r;)
            if (r[0] == '/' && r[1] == '.' && r[2] == '/')
                r += 2;
            else
                *w++ = *r++;
        *w = 0;
        s = tmp;
    }
    h = vccd_diagnostics_string_hash(s) & 1023;
    for (e = vccd_diagnostics_string_buckets[h]; e; e = e->next)
        if (!strcmp(vccd_diagnostics_string_text(e), s))
            return vccd_diagnostics_string_text(e);
    e = static_cast<vccd_diagnostics_interned_string *>(
        vccd_diagnostics_realloc(nullptr, sizeof(*e) + strlen(s) + 1));
    strcpy(vccd_diagnostics_string_text(e), s);
    e->next = vccd_diagnostics_string_buckets[h],
    vccd_diagnostics_string_buckets[h] = e;
    return vccd_diagnostics_string_text(e);
}

static bool vccd_diagnostics_key_is_seen(diag_sink *s, uint64_t key)
{
    bool dup = false;

    (void)s;
    key |= 1; /* never 0 */
    VLOCK(vccd_diagnostics_lock);
    if (2 * (vccd_diagnostics_dedup_count + 1) >
        vccd_diagnostics_dedup_capacity) {
        size_t nc = vccd_diagnostics_dedup_capacity
                        ? 2 * vccd_diagnostics_dedup_capacity
                        : 1024;
        uint64_t *n = static_cast<uint64_t *>(calloc(nc, sizeof(*n)));

        if (!n)
            abort();
        for (size_t i = 0; i < vccd_diagnostics_dedup_capacity; i++)
            if (vccd_diagnostics_dedup_keys[i])
                for (size_t k = vccd_diagnostics_dedup_keys[i] & (nc - 1);;
                     k = (k + 1) & (nc - 1))
                    if (!n[k]) {
                        n[k] = vccd_diagnostics_dedup_keys[i];
                        break;
                    }
        free(vccd_diagnostics_dedup_keys);
        vccd_diagnostics_dedup_keys = n, vccd_diagnostics_dedup_capacity = nc;
    }
    for (size_t k = key & (vccd_diagnostics_dedup_capacity - 1);;
         k = (k + 1) & (vccd_diagnostics_dedup_capacity - 1)) {
        if (vccd_diagnostics_dedup_keys[k] == key) {
            dup = true;
            vccd_diagnostics_duplicate_count++;
            break;
        }
        if (!vccd_diagnostics_dedup_keys[k]) {
            vccd_diagnostics_dedup_keys[k] = key;
            vccd_diagnostics_dedup_count++;
            break;
        }
    }
    return dup;
}

static void vccd_diagnostics_json_append(vccd_diagnostics_job *j, const char *s,
                                         size_t n)
{
    if (j->json_length + n > j->json_capacity) {
        j->json_capacity = (j->json_length + n) * 2 + 256;
        j->json = static_cast<char *>(
            vccd_diagnostics_realloc(j->json, j->json_capacity));
    }
    memcpy(j->json + j->json_length, s, n);
    j->json_length += n;
}

static void vccd_diagnostics_json_string_append(vccd_diagnostics_job *j,
                                                const char *s)
{
    vccd_diagnostics_json_append(j, "\"", 1);
    for (; *s; s++) {
        unsigned char c = static_cast<unsigned char>(*s);
        char e[8];

        if (c == '"' || c == '\\')
            e[0] = '\\', e[1] = static_cast<char>(c),
            vccd_diagnostics_json_append(j, e, 2);
        else if (c < 0x20)
            vccd_diagnostics_json_append(
                j, e, static_cast<size_t>(snprintf(e, sizeof e, "\\u%04x", c)));
        else
            vccd_diagnostics_json_append(j, s, 1);
    }
    vccd_diagnostics_json_append(j, "\"", 1);
}

/* pp: one top-level record */
static void vccd_diagnostics_record_add(diag_sink *s, const diag_sink_record *r)
{
    vccd_diagnostics_job *j = reinterpret_cast<vccd_diagnostics_job *>(s);
    struct vccd_diagnostics_record d = {static_cast<unsigned char>(r->level),
                                        nullptr, nullptr};

    {
        VLOCK(vccd_diagnostics_lock);
        d.flag = vccd_diagnostics_string_intern(r->flag, false);
        d.path = vccd_diagnostics_string_intern(r->path, true);
        if (!s->nojson &&
            (j->record_count >= VCCD_DIAGNOSTICS_UNIT_JSON_MAX ||
             vccd_diagnostics_json_bytes + j->json_length + r->jlen >
                 VCCD_DIAGNOSTICS_JSON_BUDGET))
            s->nojson = 1; /* (pp sends no more JSON for this TU) */
    }
    if (j->record_count == j->record_capacity) {
        j->record_capacity = j->record_capacity ? 2 * j->record_capacity : 8;
        j->records = static_cast<struct vccd_diagnostics_record *>(
            vccd_diagnostics_realloc(j->records,
                                     j->record_capacity * sizeof(*j->records)));
    }
    j->records[j->record_count++] = d;
    if (!r->json || s->nojson || r->jlen < 2 || r->json[0] != '{') {
        j->omitted++;
        return;
    }
    vccd_diagnostics_json_append(j, "{\"tu\":", 6);
    vccd_diagnostics_json_string_append(j, j->unit_path);
    vccd_diagnostics_json_append(j, ",", 1);
    vccd_diagnostics_json_append(j, r->json + 1, r->jlen - 1);
    vccd_diagnostics_json_append(j, "\n", 1);
}

void vccd_diagnostics_job_begin(vccd_diagnostics_job *j, const char *cwd,
                                const char *src, int dedup)
{
    size_t n;

    memset(j, 0, sizeof(*j));
    j->sink.dedup = dedup;
    j->sink.seen = vccd_diagnostics_key_is_seen;
    j->sink.record = vccd_diagnostics_record_add;
    n = (src[0] == '/' || !cwd ? 0 : strlen(cwd) + 1) + strlen(src) + 1;
    j->unit_path = static_cast<char *>(vccd_diagnostics_realloc(nullptr, n));
    if (src[0] == '/' || !cwd)
        strcpy(j->unit_path, src);
    else
        snprintf(j->unit_path, n, "%s/%s", cwd, src);
}

static void vccd_diagnostics_unit_free(vccd_diagnostics_unit *t)
{
    free(t->records);
    free(t->json);
    free(t->unit_path);
    free(t);
}

void vccd_diagnostics_job_end(vccd_diagnostics_job *j, int ok)
{
    uint32_t b = vccd_diagnostics_string_hash(j->unit_path) &
                 (VCCD_DIAGNOSTICS_BUCKETS - 1);
    vccd_diagnostics_unit *old = nullptr, *nt = nullptr;

    if (ok && j->record_count && j->omitted) {
        char n[32];

        vccd_diagnostics_json_append(j, "{\"tu\":", 6);
        vccd_diagnostics_json_string_append(j, j->unit_path);
        vccd_diagnostics_json_append(
            j, n,
            static_cast<size_t>(
                snprintf(n, sizeof n, ",\"omitted\":%u}\n", j->omitted)));
    }
    if (ok && j->record_count) {
        nt = static_cast<vccd_diagnostics_unit *>(
            vccd_diagnostics_realloc(nullptr, sizeof(*nt)));
        *nt = VCC_LITERAL(vccd_diagnostics_unit, NULL, j->unit_path, j->json,
                          j->json_length, j->records, j->record_count);
        j->unit_path = nullptr, j->json = nullptr, j->records = nullptr,
        j->record_count = 0;
    }
    {
        VLOCK(vccd_diagnostics_lock);
        for (vccd_diagnostics_unit **pp = &vccd_diagnostics_unit_buckets[b];
             *pp; pp = &(*pp)->next)
            if (!strcmp((*pp)->unit_path, nt ? nt->unit_path : j->unit_path)) {
                old = *pp;
                *pp = old->next;
                break;
            }
        if (old)
            vccd_diagnostics_json_bytes -= old->json_length;
        if (nt)
            nt->next = vccd_diagnostics_unit_buckets[b],
            vccd_diagnostics_unit_buckets[b] = nt,
            vccd_diagnostics_json_bytes += nt->json_length;
    }
    if (old)
        vccd_diagnostics_unit_free(old);
    free(j->records);
    free(j->json);
    free(j->unit_path);
    memset(j, 0, sizeof(*j));
}

void vccd_diagnostics_build_new(void)
{
    VLOCK(vccd_diagnostics_lock);
    if (vccd_diagnostics_dedup_keys)
        memset(vccd_diagnostics_dedup_keys, 0,
               vccd_diagnostics_dedup_capacity *
                   sizeof(*vccd_diagnostics_dedup_keys));
    vccd_diagnostics_dedup_count = 0;
    vccd_diagnostics_duplicate_count = 0;
}

/* ---------------- queries ---------------- */

struct vccd_diagnostics_key_count {
    const char *key;
    unsigned counts[2];
}; /* warnings, errors */

static void vccd_diagnostics_key_count_add(vccd_diagnostics_key_count **v,
                                           unsigned *n, unsigned *c,
                                           const char *k, int err)
{
    for (unsigned i = 0; i < *n; i++)
        if (!strcmp((*v)[i].key, k)) {
            (*v)[i].counts[err]++;
            return;
        }
    if (*n == *c) {
        *c = *c ? 2 * *c : 16;
        *v = static_cast<vccd_diagnostics_key_count *>(
            vccd_diagnostics_realloc(*v, *c * sizeof(**v)));
    }
    (*v)[(*n)++] =
        VCC_LITERAL(vccd_diagnostics_key_count, k, {!err, (unsigned int)(err)});
}

static int vccd_diagnostics_key_compare(const void *a, const void *b)
{
    const vccd_diagnostics_key_count
        *x = static_cast<const vccd_diagnostics_key_count *>(a),
        *y = static_cast<const vccd_diagnostics_key_count *>(b);
    unsigned tx = x->counts[0] + x->counts[1], ty = y->counts[0] + y->counts[1];

    return tx != ty ? (tx < ty) - (tx > ty) : strcmp(x->key, y->key);
}

static int vccd_diagnostics_unit_compare(const void *a, const void *b)
{
    return strcmp((*static_cast<vccd_diagnostics_unit *const *>(a))->unit_path,
                  (*static_cast<vccd_diagnostics_unit *const *>(b))->unit_path);
}

static bool vccd_diagnostics_write(int fd, const char *s, size_t n)
{
    while (n) {
        ssize_t w = write(fd, s, n);

        if (w <= 0)
            return false;
        s += w, n -= static_cast<size_t>(w);
    }
    return true;
}

static void vccd_diagnostics_table_print(int fd, const char *title,
                                         vccd_diagnostics_key_count *v,
                                         unsigned n)
{
    char line[4200];

    if (!n)
        return;
    qsort(v, n, sizeof(*v), vccd_diagnostics_key_compare);
    dprintf(fd, "%s:\n", title);
    for (const auto &count : vspan(v, n)) {
        int l = snprintf(line, sizeof line, "  %6u warning%s %6u error%s  %s\n",
                         count.counts[0], count.counts[0] == 1 ? " " : "s",
                         count.counts[1], count.counts[1] == 1 ? " " : "s",
                         count.key);

        vccd_diagnostics_write(
            fd, line,
            static_cast<size_t>(l < static_cast<int>(sizeof line)
                                    ? l
                                    : static_cast<int>(sizeof line) - 1));
    }
}

int vccd_diagnostics_query(const char *what, int fd, int errfd)
{
    vccd_diagnostics_unit **all = nullptr;
    size_t n = 0, c = 0;
    int json = what && !strcmp(what, "json");

    if (what && !json && strcmp(what, "summary")) {
        dprintf(errfd, "vcc: error: --vccd-diagnostics=%s: summary or json\n",
                what);
        return 1;
    }
    VLOCK_AS(dg, vccd_diagnostics_lock);
    for (vccd_diagnostics_unit *head : vccd_diagnostics_unit_buckets)
        for (vccd_diagnostics_unit *t = head; t; t = t->next) {
            if (n == c)
                all = static_cast<vccd_diagnostics_unit **>(
                    vccd_diagnostics_realloc(all, (c = c ? 2 * c : 64) *
                                                      sizeof(*all)));
            all[n++] = t;
        }
    if (n)
        qsort(all, n, sizeof(*all), vccd_diagnostics_unit_compare);
    if (json) {
        for (auto entry : vspan(all, n))
            vccd_diagnostics_write(fd, entry->json, entry->json_length);
    } else {
        vccd_diagnostics_key_count *fl = nullptr, *fi = nullptr;
        unsigned nfl = 0, cfl = 0, nfi = 0, cfi = 0, w = 0, e = 0;

        for (auto entry : vspan(all, n))
            for (unsigned k = 0; k < entry->record_count; k++) {
                const struct vccd_diagnostics_record *r = &entry->records[k];
                int err = r->level >= DIAG_LEVEL_ERROR;

                if (r->level < DIAG_LEVEL_WARNING)
                    continue;
                err ? e++ : w++;
                vccd_diagnostics_key_count_add(
                    &fl, &nfl, &cfl, r->flag ? r->flag : "(no flag)", err);
                vccd_diagnostics_key_count_add(
                    &fi, &nfi, &cfi, r->path ? r->path : "(no file)", err);
            }
        dprintf(fd,
                "vccd: %u warning%s and %u error%s in %zu TU%s; %lu header "
                "warning%s left out in this build\n",
                w, w == 1 ? "" : "s", e, e == 1 ? "" : "s", n,
                n == 1 ? "" : "s", vccd_diagnostics_duplicate_count,
                vccd_diagnostics_duplicate_count == 1 ? "" : "s");
        for (auto &count : vspan(fl, nfl))
            if (strcmp(count.key, "(no flag)")) {
                char *f = static_cast<char *>(
                    vccd_diagnostics_realloc(nullptr, strlen(count.key) + 3));

                strcpy(f, "-W"), strcat(f, count.key);
                count.key = f;
            } else {
                count.key = vccd_diagnostics_strdup(count.key);
            }
        vccd_diagnostics_table_print(fd, "by flag", fl, nfl);
        vccd_diagnostics_table_print(fd, "by file", fi, nfi);
        for (unsigned i = 0; i < nfl; i++)
            free(VUNCONST(char *, fl[i].key));
        free(fl);
        free(fi);
    }
    VUNLOCK(dg);
    free(all);
    return 0;
}
