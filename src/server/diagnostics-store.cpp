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
#include <array>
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
#include "common/fail.h"

namespace vccd
{

struct DiagnosticsRecord {
    unsigned char level;
    const char *flag,
        *path; /* interned (vccd_diagnostics_interned_string): never freed */
};

/* JSON kept: at most this many records per TU and bytes in all (a -pedantic kernel
   build has 1.2 million records); past it a TU keeps counts and an "omitted" line */
constexpr auto VCCD_DIAGNOSTICS_UNIT_JSON_MAX = 500;
constexpr auto VCCD_DIAGNOSTICS_JSON_BUDGET = 64u << 20;

struct DiagnosticsUnit {
    vccd::DiagnosticsUnit *next;
    char *unit_path, *json;
    size_t json_length;
    vccd::DiagnosticsRecord *records;
    unsigned record_count;
};

struct DiagnosticsInternedString {
    vccd::DiagnosticsInternedString *next;
};

static inline char *diagnostics_string_text(vccd::DiagnosticsInternedString *p)
{
    return reinterpret_cast<char *>(p + 1);
}

constexpr auto VCCD_DIAGNOSTICS_BUCKETS = 4096;

static pthread_mutex_t diagnostics_lock = PTHREAD_MUTEX_INITIALIZER;
static vccd::DiagnosticsUnit
    *diagnostics_unit_buckets[VCCD_DIAGNOSTICS_BUCKETS];
static uint64_t
    *diagnostics_dedup_keys; /* dedup keys of this build (0: empty slot) */
static size_t diagnostics_dedup_capacity, diagnostics_dedup_count;
static unsigned long diagnostics_duplicate_count;
static size_t diagnostics_json_bytes; /* in all tents */
static std::array<vccd::DiagnosticsInternedString *, 1024>
    diagnostics_string_buckets;

static void *diagnostics_realloc(void *p, size_t n)
{
    p = realloc(p, n);
    if (!p) {
        common::out_of_memory();
    }
    return p;
}

static char *diagnostics_strdup(const char *s)
{
    if (s) {
        return strcpy(static_cast<char *>(
                          vccd::diagnostics_realloc(nullptr, strlen(s) + 1)),
                      s);
    } else {
        return nullptr;
    }
}

static uint32_t diagnostics_string_hash(const char *s)
{
    uint32_t h = 2166136261u;

    while (*s)
        h = (h ^ static_cast<unsigned char>(*s++)) * 16777619u;
    return h;
}

/* under dmu: s (a file's path without "/./": an include "./h.h"), kept for good */
static const char *diagnostics_string_intern(const char *s, bool path)
{
    char tmp[4096];
    uint32_t h;
    vccd::DiagnosticsInternedString *e;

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
    h = vccd::diagnostics_string_hash(s) & 1023;
    for (e = vccd::diagnostics_string_buckets[h]; e; e = e->next)
        if (!strcmp(vccd::diagnostics_string_text(e), s))
            return vccd::diagnostics_string_text(e);
    e = static_cast<vccd::DiagnosticsInternedString *>(
        vccd::diagnostics_realloc(nullptr, sizeof(*e) + strlen(s) + 1));
    strcpy(vccd::diagnostics_string_text(e), s);
    e->next = vccd::diagnostics_string_buckets[h],
    vccd::diagnostics_string_buckets[h] = e;
    return vccd::diagnostics_string_text(e);
}

static bool diagnostics_key_is_seen(pp::diag_sink *s, uint64_t key)
{
    bool dup = false;

    (void)s;
    key |= 1; /* never 0 */
    VLOCK(vccd::diagnostics_lock);
    if (2 * (vccd::diagnostics_dedup_count + 1) >
        vccd::diagnostics_dedup_capacity) {
        size_t nc;
        if (vccd::diagnostics_dedup_capacity) {
            nc = 2 * vccd::diagnostics_dedup_capacity;
        } else {
            nc = 1024;
        }
        auto *n = static_cast<uint64_t *>(calloc(nc, sizeof(uint64_t)));

        if (!n)
            common::out_of_memory();
        for (size_t i = 0; i < vccd::diagnostics_dedup_capacity; i++)
            if (vccd::diagnostics_dedup_keys[i])
                for (size_t k = vccd::diagnostics_dedup_keys[i] & (nc - 1);;
                     k = (k + 1) & (nc - 1))
                    if (!n[k]) {
                        n[k] = vccd::diagnostics_dedup_keys[i];
                        break;
                    }
        free(vccd::diagnostics_dedup_keys);
        vccd::diagnostics_dedup_keys = n, vccd::diagnostics_dedup_capacity = nc;
    }
    for (size_t k = key & (vccd::diagnostics_dedup_capacity - 1);;
         k = (k + 1) & (vccd::diagnostics_dedup_capacity - 1)) {
        if (vccd::diagnostics_dedup_keys[k] == key) {
            dup = true;
            vccd::diagnostics_duplicate_count++;
            break;
        }
        if (!vccd::diagnostics_dedup_keys[k]) {
            vccd::diagnostics_dedup_keys[k] = key;
            vccd::diagnostics_dedup_count++;
            break;
        }
    }
    return dup;
}

static void diagnostics_json_append(vccd::DiagnosticsJob *j, const char *s,
                                    size_t n)
{
    if (j->json_length + n > j->json_capacity) {
        j->json_capacity = (j->json_length + n) * 2 + 256;
        j->json = static_cast<char *>(
            vccd::diagnostics_realloc(j->json, j->json_capacity));
    }
    memcpy(j->json + j->json_length, s, n);
    j->json_length += n;
}

static void diagnostics_json_string_append(vccd::DiagnosticsJob *j,
                                           const char *s)
{
    vccd::diagnostics_json_append(j, "\"", 1);
    for (; *s; s++) {
        auto c = static_cast<unsigned char>(*s);
        std::array<char, 8> e;

        if (c == '"' || c == '\\')
            e[0] = '\\', e[1] = static_cast<char>(c),
            vccd::diagnostics_json_append(j, e.data(), 2);
        else if (c < 0x20)
            vccd::diagnostics_json_append(
                j, e.data(),
                static_cast<size_t>(
                    snprintf(e.data(), sizeof e, "\\u%04x", c)));
        else
            vccd::diagnostics_json_append(j, s, 1);
    }
    vccd::diagnostics_json_append(j, "\"", 1);
}

/* pp: one top-level record */
static void diagnostics_record_add(pp::diag_sink *s,
                                   const pp::diag_sink_record *r)
{
    auto *j = reinterpret_cast<vccd::DiagnosticsJob *>(s);
    vccd::DiagnosticsRecord d = {.level = static_cast<unsigned char>(r->level),
                                 .flag = nullptr,
                                 .path = nullptr};

    {
        VLOCK(vccd::diagnostics_lock);
        d.flag = vccd::diagnostics_string_intern(r->flag, false);
        d.path = vccd::diagnostics_string_intern(r->path, true);
        if (!s->nojson &&
            (j->record_count >= VCCD_DIAGNOSTICS_UNIT_JSON_MAX ||
             vccd::diagnostics_json_bytes + j->json_length + r->jlen >
                 VCCD_DIAGNOSTICS_JSON_BUDGET))
            s->nojson = 1; /* (pp sends no more JSON for this TU) */
    }
    if (j->record_count == j->record_capacity) {
        if (j->record_capacity) {
            j->record_capacity = 2 * j->record_capacity;
        } else {
            j->record_capacity = 8;
        }
        j->records =
            static_cast<vccd::DiagnosticsRecord *>(vccd::diagnostics_realloc(
                j->records, j->record_capacity * sizeof(*j->records)));
    }
    j->records[j->record_count++] = d;
    if (!r->json || s->nojson || r->jlen < 2 || r->json[0] != '{') {
        j->omitted++;
        return;
    }
    vccd::diagnostics_json_append(j, "{\"tu\":", 6);
    vccd::diagnostics_json_string_append(j, j->unit_path);
    vccd::diagnostics_json_append(j, ",", 1);
    vccd::diagnostics_json_append(j, r->json + 1, r->jlen - 1);
    vccd::diagnostics_json_append(j, "\n", 1);
}

void diagnostics_job_begin(vccd::DiagnosticsJob *j, const char *cwd,
                           const char *src, int dedup)
{
    size_t n;

    memset(j, 0, sizeof(*j));
    j->sink.dedup = dedup;
    j->sink.seen = vccd::diagnostics_key_is_seen;
    j->sink.record = vccd::diagnostics_record_add;
    n = (src[0] == '/' || !cwd ? 0 : strlen(cwd) + 1) + strlen(src) + 1;
    j->unit_path = static_cast<char *>(vccd::diagnostics_realloc(nullptr, n));
    if (src[0] == '/' || !cwd)
        strcpy(j->unit_path, src);
    else
        snprintf(j->unit_path, n, "%s/%s", cwd, src);
}

static void diagnostics_unit_free(vccd::DiagnosticsUnit *t)
{
    free(t->records);
    free(t->json);
    free(t->unit_path);
    free(t);
}

void diagnostics_job_end(vccd::DiagnosticsJob *j, int ok)
{
    uint32_t b = vccd::diagnostics_string_hash(j->unit_path) &
                 (VCCD_DIAGNOSTICS_BUCKETS - 1);
    vccd::DiagnosticsUnit *old = nullptr, *nt = nullptr;

    if (ok && j->record_count && j->omitted) {
        std::array<char, 32> n;

        vccd::diagnostics_json_append(j, "{\"tu\":", 6);
        vccd::diagnostics_json_string_append(j, j->unit_path);
        vccd::diagnostics_json_append(
            j, n.data(),
            static_cast<size_t>(snprintf(n.data(), sizeof n,
                                         ",\"omitted\":%u}\n", j->omitted)));
    }
    if (ok && j->record_count) {
        nt = static_cast<vccd::DiagnosticsUnit *>(
            vccd::diagnostics_realloc(nullptr, sizeof(*nt)));
        *nt = VCC_LITERAL(vccd::DiagnosticsUnit, NULL, j->unit_path, j->json,
                          j->json_length, j->records, j->record_count);
        j->unit_path = nullptr, j->json = nullptr, j->records = nullptr,
        j->record_count = 0;
    }
    {
        VLOCK(vccd::diagnostics_lock);
        for (vccd::DiagnosticsUnit **pp = &vccd::diagnostics_unit_buckets[b];
             *pp; pp = &(*pp)->next) {
            char *__s2;
            if (nt) {
                __s2 = nt->unit_path;
            } else {
                __s2 = j->unit_path;
            }
            if (!strcmp((*pp)->unit_path, __s2)) {
                old = *pp;
                *pp = old->next;
                break;
            }
        }
        if (old)
            vccd::diagnostics_json_bytes -= old->json_length;
        if (nt)
            nt->next = vccd::diagnostics_unit_buckets[b],
            vccd::diagnostics_unit_buckets[b] = nt,
            vccd::diagnostics_json_bytes += nt->json_length;
    }
    if (old)
        vccd::diagnostics_unit_free(old);
    free(j->records);
    free(j->json);
    free(j->unit_path);
    memset(j, 0, sizeof(*j));
}

void diagnostics_build_new()
{
    VLOCK(vccd::diagnostics_lock);
    if (vccd::diagnostics_dedup_keys)
        memset(vccd::diagnostics_dedup_keys, 0,
               vccd::diagnostics_dedup_capacity *
                   sizeof(*vccd::diagnostics_dedup_keys));
    vccd::diagnostics_dedup_count = 0;
    vccd::diagnostics_duplicate_count = 0;
}

/* ---------------- queries ---------------- */

struct DiagnosticsKeyCount {
    const char *key;
    std::array<unsigned, 2> counts;
}; /* warnings, errors */

static void diagnostics_key_count_add(vccd::DiagnosticsKeyCount **v,
                                      unsigned *n, unsigned *c, const char *k,
                                      int err)
{
    for (unsigned i = 0; i < *n; i++)
        if (!strcmp((*v)[i].key, k)) {
            (*v)[i].counts[static_cast<size_t>(err)]++;
            return;
        }
    if (*n == *c) {
        if (*c) {
            *c = 2 * *c;
        } else {
            *c = 16;
        }
        *v = static_cast<vccd::DiagnosticsKeyCount *>(
            vccd::diagnostics_realloc(*v, *c * sizeof(**v)));
    }
    (*v)[(*n)++] =
        VCC_LITERAL(vccd::DiagnosticsKeyCount, k, {!err, (unsigned int)(err)});
}

static int diagnostics_key_compare(const void *a, const void *b)
{
    const auto *x = static_cast<const vccd::DiagnosticsKeyCount *>(a),
               *y = static_cast<const vccd::DiagnosticsKeyCount *>(b);
    unsigned tx = x->counts[0] + x->counts[1], ty = y->counts[0] + y->counts[1];

    if (tx != ty) {
        return (tx < ty) - (tx > ty);
    } else {
        return strcmp(x->key, y->key);
    }
}

static int diagnostics_unit_compare(const void *a, const void *b)
{
    return strcmp((*static_cast<vccd::DiagnosticsUnit *const *>(a))->unit_path,
                  (*static_cast<vccd::DiagnosticsUnit *const *>(b))->unit_path);
}

static bool diagnostics_write(int fd, const char *s, size_t n)
{
    while (n) {
        ssize_t w = write(fd, s, n);

        if (w <= 0)
            return false;
        s += w, n -= static_cast<size_t>(w);
    }
    return true;
}

static void diagnostics_table_print(int fd, const char *title,
                                    vccd::DiagnosticsKeyCount *v, unsigned n)
{
    std::array<char, 4200> line;

    if (!n)
        return;
    qsort(v, n, sizeof(*v), vccd::diagnostics_key_compare);
    dprintf(fd, "%s:\n", title);
    for (const auto &count : common::vspan(v, n)) {
        const char *selected;
        if (count.counts[0] == 1) {
            selected = " ";
        } else {
            selected = "s";
        }
        const char *selected_2;
        if (count.counts[1] == 1) {
            selected_2 = " ";
        } else {
            selected_2 = "s";
        }
        int l = snprintf(line.data(), sizeof line,
                         "  %6u warning%s %6u error%s  %s\n", count.counts[0],
                         selected, count.counts[1], selected_2, count.key);

        size_t selected_3;
        if (l < static_cast<int>(sizeof line)) {
            selected_3 = static_cast<size_t>(l);
        } else {
            selected_3 = static_cast<size_t>(static_cast<int>(sizeof line) - 1);
        }
        vccd::diagnostics_write(fd, line.data(),
                                static_cast<size_t>(selected_3));
    }
}

int diagnostics_query(const char *what, int fd, int errfd)
{
    vccd::DiagnosticsUnit **all = nullptr;
    size_t n = 0, c = 0;
    int json = what && !strcmp(what, "json");

    if (what && !json && strcmp(what, "summary")) {
        dprintf(errfd, "vcc: error: --vccd-diagnostics=%s: summary or json\n",
                what);
        return 1;
    }
    VLOCK_AS(dg, vccd::diagnostics_lock);
    for (vccd::DiagnosticsUnit *head : vccd::diagnostics_unit_buckets)
        for (vccd::DiagnosticsUnit *t = head; t; t = t->next) {
            if (n == c)
                all = static_cast<vccd::DiagnosticsUnit **>(
                    vccd::diagnostics_realloc(all, (c = c ? 2 * c : 64) *
                                                       sizeof(*all)));
            all[n++] = t;
        }
    if (n)
        qsort(all, n, sizeof(*all), vccd::diagnostics_unit_compare);
    if (json) {
        for (auto entry : common::vspan(all, n))
            vccd::diagnostics_write(fd, entry->json, entry->json_length);
    } else {
        vccd::DiagnosticsKeyCount *fl = nullptr, *fi = nullptr;
        unsigned nfl = 0, cfl = 0, nfi = 0, cfi = 0, w = 0, e = 0;

        for (auto entry : common::vspan(all, n))
            for (unsigned k = 0; k < entry->record_count; k++) {
                const struct vccd::DiagnosticsRecord *r = &entry->records[k];
                int err = r->level >= pp::DIAG_LEVEL_ERROR;

                if (r->level < pp::DIAG_LEVEL_WARNING)
                    continue;
                if (err) {
                    e++;
                } else {
                    w++;
                }
                const char *selected;
                if (r->flag) {
                    selected = r->flag;
                } else {
                    selected = "(no flag)";
                }
                vccd::diagnostics_key_count_add(&fl, &nfl, &cfl, selected, err);
                const char *selected_2;
                if (r->path) {
                    selected_2 = r->path;
                } else {
                    selected_2 = "(no file)";
                }
                vccd::diagnostics_key_count_add(&fi, &nfi, &cfi, selected_2,
                                                err);
            }
        const char *selected_3;
        if (w == 1) {
            selected_3 = "";
        } else {
            selected_3 = "s";
        }
        const char *selected_4;
        if (e == 1) {
            selected_4 = "";
        } else {
            selected_4 = "s";
        }
        const char *selected_5;
        if (n == 1) {
            selected_5 = "";
        } else {
            selected_5 = "s";
        }
        const char *selected_6;
        if (vccd::diagnostics_duplicate_count == 1) {
            selected_6 = "";
        } else {
            selected_6 = "s";
        }
        dprintf(fd,
                "vccd: %u warning%s and %u error%s in %zu TU%s; %lu header "
                "warning%s left out in this build\n",
                w, selected_3, e, selected_4, n, selected_5,
                vccd::diagnostics_duplicate_count, selected_6);
        for (auto &count : common::vspan(fl, nfl))
            if (strcmp(count.key, "(no flag)")) {
                char *f = static_cast<char *>(
                    vccd::diagnostics_realloc(nullptr, strlen(count.key) + 3));

                strcpy(f, "-W"), strcat(f, count.key);
                count.key = f;
            } else {
                count.key = vccd::diagnostics_strdup(count.key);
            }
        vccd::diagnostics_table_print(fd, "by flag", fl, nfl);
        vccd::diagnostics_table_print(fd, "by file", fi, nfi);
        for (unsigned i = 0; i < nfl; i++)
            free(VUNCONST(char *, fl[i].key));
        free(fl);
        free(fi);
    }
    VUNLOCK(dg);
    free(all);
    return 0;
}

} // namespace vccd
