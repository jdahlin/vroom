/*
 * fixdep inside vccd: the kernel's scripts/basic/fixdep (Kai Germaschewski,
 * GPL-2.0) on a dependency file, writing the .cmd file itself.  Output is
 * byte-identical to fixdep's: the dep-file parser is a straight port, and
 * the CONFIG_ scan is the same raw-text scan (comments and strings count).
 *
 * The difference is where the text comes from: every listed file goes
 * through the token cache (lex_file_get), where the compile has usually just
 * read it, and each file's CONFIG_ names are found once per process and
 * kept (files never change under vccd, as for the token cache).  fixdep
 * opens and reads all ~900 headers of a TU every time (~29 ms CPU per TU).
 */
#include <atomic>
#include <array>
#include <ctype.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/fd.h"
#include "common/attributes.h"
#include "common/intern.h"
#include "frontend/lex/lex.h"
#include "utils/fixdep.h"
#include "common/buffer.h"
#include "common/span.h"
#include "common/fail.h"

namespace utils
{

/* ---------------- output buffer ---------------- */

/* ---------------- fixdep's hash sets (per job) ---------------- */

struct Item {
    utils::Item *next;
    unsigned int len, hash;
};

static inline char *item_name(utils::Item *p)
{
    return reinterpret_cast<char *>(p + 1);
}

constexpr auto FIXDEP_HASH_SIZE = 256;

static unsigned int string_hash(const char *str, unsigned int sz)
{
    unsigned int hash = 2166136261U;

    for (auto entry : common::vspan(str, sz))
        hash = (hash ^ static_cast<unsigned char>(entry)) * 0x01000193;
    return hash;
}

/* true if name was there; otherwise added */
static bool table_contains(const char *name, unsigned int len,
                           utils::Item *tab[])
{
    unsigned int hash = utils::string_hash(name, len);
    utils::Item *a;

    for (a = tab[hash % FIXDEP_HASH_SIZE]; a; a = a->next)
        if (a->hash == hash && a->len == len &&
            !memcmp(utils::item_name(a), name, len))
            return true;
    a = static_cast<utils::Item *>(malloc(sizeof(*a) + len));
    if (!a)
        common::out_of_memory();
    memcpy(utils::item_name(a), name, len);
    a->len = len;
    a->hash = hash;
    a->next = tab[hash % FIXDEP_HASH_SIZE];
    tab[hash % FIXDEP_HASH_SIZE] = a;
    return false;
}

static void table_free(utils::Item *tab[])
{
    for (int i = 0; i < FIXDEP_HASH_SIZE; i++)
        for (utils::Item *a = tab[i], *n; a; a = n) {
            n = a->next;
            free(a);
        }
}

/* ---------------- CONFIG_ names per file, cached ---------------- */

static int string_ends_with(const char *s, size_t slen, const char *sub)
{
    size_t sublen = strlen(sub);

    return sublen <= slen && !memcmp(s + slen - sublen, sub, sublen);
}

/*
 * fixdep's parse_config_file on NUL-terminated text: the names in order of
 * first occurrence, deduplicated within the file, as "NAME\n" lines.
 */
static char *configs_scan(const char *text)
{
    std::array<utils::Item *, FIXDEP_HASH_SIZE> seen = {nullptr};
    common::Buffer b = {.p = nullptr};
    const char *p = text, *q, *r;

    while ((p = strstr(p, "CONFIG_"))) {
        if (p > text &&
            (isalnum(static_cast<unsigned char>(p[-1])) || p[-1] == '_')) {
            p += 7;
            continue;
        }
        p += 7;
        q = p;
        while (isalnum(static_cast<unsigned char>(*q)) || *q == '_')
            q++;
        if (utils::string_ends_with(p, static_cast<size_t>(q - p), "_MODULE")) {
            r = q - 7;
        } else {
            r = q;
        }
        if (r > p && !utils::table_contains(p, static_cast<unsigned int>(r - p),
                                            seen.data())) {
            common::buffer_append(&b, p, static_cast<size_t>(r - p));
            common::buffer_append(&b, "\n", 1);
        }
        p = q;
    }
    common::buffer_append(&b, "", 1);
    utils::table_free(seen.data());
    return b.p;
}

/* f's names, computed once per file (the cache entry is immortal); a racing thread may scan too */
static const char *file_configs(const lex::File *f)
{
    lex::File *w = VUNCONST(lex::File *, f);
    char *names = std::atomic_ref(w->fixdep).load(std::memory_order_acquire),
         *exp = nullptr;

    if (names)
        return names;
    names = utils::configs_scan(f->src);
    if (!std::atomic_ref(w->fixdep).compare_exchange_strong(
            exp, names, std::memory_order_acq_rel, std::memory_order_acquire)) {
        free(names);
        names = exp;
    }
    return names;
}

/* ---------------- fixdep's fixdep_depfile_parse ---------------- */

static int file_is_ignored(const char *s, size_t len)
{
    return utils::string_ends_with(s, len, "include/generated/autoconf.h");
}

static int file_is_unparsed(const char *s, size_t len)
{
    return utils::string_ends_with(s, len, ".rlib") ||
           utils::string_ends_with(s, len, ".rmeta") ||
           utils::string_ends_with(s, len, ".so");
}

struct Job {
    const char *cwd;
    common::Buffer *output;
    utils::Item **configs;
    char error_message[512];
};

static int file_use(utils::Job *j, const char *path)
{
    std::array<char, 4096> abs;
    const lex::File *f;
    const char *names;

    if (path[0] != '/' && j->cwd)
        snprintf(abs.data(), sizeof(abs), "%s/%s", j->cwd, path);
    else
        snprintf(abs.data(), sizeof(abs), "%s", path);
    f = lex::file_get(abs.data(), strlen(abs.data()));
    if (!f) {
        snprintf(j->error_message, sizeof(j->error_message),
                 "fixdep: error opening file: %s: %s\n", path,
                 strerror(ENOENT));
        return -1;
    }
    for (names = utils::file_configs(f); *names;) {
        const char *e = strchr(names, '\n');

        if (!utils::table_contains(names, static_cast<unsigned int>(e - names),
                                   j->configs)) {
            common::buffer_string_append(j->output,
                                         "    $(wildcard include/config/");
            common::buffer_append(j->output, names,
                                  static_cast<size_t>(e - names));
            common::buffer_string_append(j->output, ") \\\n");
        }
        names = e + 1;
    }
    return 0;
}

static int depfile_parse(utils::Job *j, char *p, const char *target)
{
    std::array<utils::Item *, FIXDEP_HASH_SIZE> files = {nullptr};
    bool saw_any_target = false, is_target = true, is_source = false,
         need_parse;
    char *q, saved_c;
    int rc = 0;

    while (*p && !rc) {
        switch (*p) {
        case '#':
            p++;
            while (*p != '\0' && *p != '\n') {
                if (*p == '\\')
                    p++;
                p++;
            }
            continue;
        case ' ':
        case '\t':
            p++;
            continue;
        case '\\':
            if (p[1] == '\n') {
                p += 2;
                continue;
            }
            break;
        case '\n':
            p++;
            is_target = true;
            continue;
        case ':':
            p++;
            is_target = false;
            is_source = true;
            continue;
        }
        q = p;
        while (*q != ' ' && *q != '\t' && *q != '\n' && *q != '#' &&
               *q != ':') {
            if (*q == '\\') {
                if (q[1] == '\n')
                    break;
                if (q[1] == '#' || q[1] == ':') {
                    memmove(p + 1, p, static_cast<size_t>(q - p));
                    p++;
                }
                q++;
            }
            if (*q == '\0')
                break;
            q++;
        }
        if (is_target) {
            p = q;
            continue;
        }
        saved_c = *q;
        *q = '\0';
        need_parse = false;
        if (is_source) {
            if (!saw_any_target) {
                saw_any_target = true;
                common::buffer_string_append(j->output, "source_");
                common::buffer_string_append(j->output, target);
                common::buffer_string_append(j->output, " := ");
                common::buffer_string_append(j->output, p);
                common::buffer_string_append(j->output, "\n\n");
                common::buffer_string_append(j->output, "deps_");
                common::buffer_string_append(j->output, target);
                common::buffer_string_append(j->output, " := \\\n");
                need_parse = true;
            }
        } else if (!utils::file_is_ignored(p, static_cast<size_t>(q - p)) &&
                   !utils::table_contains(p, static_cast<unsigned int>(q - p),
                                          files.data())) {
            common::buffer_string_append(j->output, "  ");
            common::buffer_string_append(j->output, p);
            common::buffer_string_append(j->output, " \\\n");
            need_parse = true;
        }
        if (need_parse &&
            !utils::file_is_unparsed(p, static_cast<size_t>(q - p)))
            rc = utils::file_use(j, p);
        is_source = false;
        *q = saved_c;
        p = q;
    }
    utils::table_free(files.data());
    if (rc)
        return rc;
    if (!saw_any_target) {
        snprintf(j->error_message, sizeof(j->error_message),
                 "fixdep: parse error; no targets found\n");
        return -1;
    }
    common::buffer_string_append(j->output, "\n");
    common::buffer_string_append(j->output, target);
    common::buffer_string_append(j->output, ": $(deps_");
    common::buffer_string_append(j->output, target);
    common::buffer_string_append(j->output, ")\n\n$(deps_");
    common::buffer_string_append(j->output, target);
    common::buffer_string_append(j->output, "):\n");
    return 0;
}

/* ---------------- entry ---------------- */

static char *file_read(const char *cwd, const char *path, char *abs, size_t cap)
{
    port::FileStat st;
    char *buf;
    int fd;

    if (path[0] != '/' && cwd)
        snprintf(abs, cap, "%s/%s", cwd, path);
    else
        snprintf(abs, cap, "%s", path);
    fd = port::fd_open(abs, port::OPEN_READ);
    if (fd < 0)
        return nullptr;
    if (port::fd_stat(fd, &st) ||
        !(buf = static_cast<char *>(
              malloc(static_cast<size_t>(st.st_size) + 1)))) {
        port::fd_close(fd);
        return nullptr;
    }
    if (port::fd_read(fd, buf, static_cast<size_t>(st.st_size)) != st.st_size) {
        free(buf);
        port::fd_close(fd);
        return nullptr;
    }
    buf[st.st_size] = 0;
    port::fd_close(fd);
    return buf;
}

int fixdep_run(const char *cwd, const char *depfile, const char *target,
               const char *cmdline, const char *cmdfile, int errfd)
{
    std::array<char, 4096> dabs;
    std::array<char, 4096> oabs;
    std::array<utils::Item *, FIXDEP_HASH_SIZE> configs = {nullptr};
    common::Buffer o = {.p = nullptr};
    utils::Job j = {.cwd = cwd, .output = &o, .configs = configs.data()};

    common::
        intern_init(); /* the token cache interns; vsh may run fixdep before any compile */
    char *d = utils::file_read(cwd, depfile, dabs.data(), sizeof(dabs));
    int fd, rc;

    if (!d) {
        port::fd_printf(errfd, "fixdep: error opening file: %s: %s\n", depfile,
                        strerror(errno));
        return 2;
    }
    common::buffer_string_append(&o, "savedcmd_");
    common::buffer_string_append(&o, target);
    common::buffer_string_append(&o, " := ");
    common::buffer_string_append(&o, cmdline);
    common::buffer_string_append(&o, "\n\n");
    rc = utils::depfile_parse(&j, d, target);
    free(d);
    utils::table_free(configs.data());
    if (rc) {
        port::fd_printf(errfd, "%s", j.error_message);
        free(o.p);
        return 2;
    }
    if (cmdfile[0] != '/' && cwd)
        snprintf(oabs.data(), sizeof(oabs), "%s/%s", cwd, cmdfile);
    else
        snprintf(oabs.data(), sizeof(oabs), "%s", cmdfile);
    fd = port::fd_open(oabs.data(),
                       port::OPEN_WRITE | port::OPEN_CREATE | port::OPEN_TRUNC |
                           port::OPEN_CLOEXEC,
                       0644);
    rc = fd < 0 || port::fd_write(fd, o.p, o.n) != static_cast<ptrdiff_t>(o.n);
    if (fd >= 0 && port::fd_close(fd))
        rc = 1;
    free(o.p);
    if (rc) {
        port::fd_printf(errfd,
                        "fixdep: not all data was written to the output\n");
        return 1;
    }
    port::path_remove(dabs.data()); /* rm -f $(depfile) */
    return 0;
}

} // namespace utils
