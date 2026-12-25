/* The warning state: `#pragma diagnostic`, the -W options and each warning's level. */
#include <array>
#include "../frontend/pp/pp-internal.h"
#include "common/buffer.h"
#include "port/cpu.h"
#include <ctype.h>
#include <errno.h>

namespace pp
{

/* ---------------- #pragma clang/GCC diagnostic ---------------- */

enum { DiagPragmaIgnored = 1, DiagPragmaWarning, DiagPragmaError };

/* a new state at loc (the current one + node n, or a popped one) */
static void diag_pragma_state_push(pp::Context *p, uint32_t st, uint32_t loc)
{
    if (!p->diagnostic_transitions)
        p->diagnostic_transitions =
            static_cast<decltype(p->diagnostic_transitions)>(
                common::region_alloc(&p->permanent_region,
                                     4096 *
                                         sizeof(*p->diagnostic_transitions)));
    if (p->diagnostic_transition_count < 4096)
        p->diagnostic_transitions[p->diagnostic_transition_count].loc = loc,
        p->diagnostic_transitions[p->diagnostic_transition_count++].st = st;
    p->diagnostic_current = st;
}

/* "push", "pop", "ignored|warning|error|fatal \"-Wflag\"" (after "clang diagnostic") */
VPRIV void diag_pragma_handle(pp::Context *p, const char *q, const char *e,
                              uint32_t loc)
{
    static const auto acts = std::to_array<const char *const>(
        {"ignored", "warning", "error", "fatal"});
    size_t n;
    int act = 0;

    while (q < e && (*q == ' ' || *q == '\t'))
        q++;
    for (n = 0; q + n < e && ((q[n] >= 'a' && q[n] <= 'z') || q[n] == '_'); n++)
        ;
    if (n == 4 && !memcmp(q, "push", 4)) {
        if (p->diagnostic_stack_depth < 64)
            p->diagnostic_stack[p->diagnostic_stack_depth++] =
                p->diagnostic_current;
        return;
    }
    if (n == 3 && !memcmp(q, "pop", 3)) {
        if (p->diagnostic_stack_depth) /* (clang: "pragma diagnostic pop could not pop, no matching push") */
            diag_pragma_state_push(
                p, p->diagnostic_stack[--p->diagnostic_stack_depth], loc);
        return;
    }
    for (int i = 0; i < 4; i++)
        if (strlen(acts[static_cast<size_t>(i)]) == n &&
            !memcmp(q, acts[static_cast<size_t>(i)], n)) {
            if (i < 2) {
                act = i + 1;
            } else {
                act = pp::DiagPragmaError;
            }
        }
    if (!act)
        return;
    q += n;
    while (q < e && (*q == ' ' || *q == '\t'))
        q++;
    if (q + 3 >= e || q[0] != '"' || q[1] != '-' || q[2] != 'W')
        return;
    q += 3;
    for (n = 0; q + n < e && q[n] != '"'; n++)
        ;
    if (n >= sizeof(p->diagnostic_nodes->name) ||
        (n > 3 && !memcmp(q, "no-", 3)))
        return;
    if (!p->diagnostic_nodes) {
        p->diagnostic_nodes =
            static_cast<pp::DiagnosticNode *>(common::region_alloc(
                &p->permanent_region, 4096 * sizeof(*p->diagnostic_nodes)));
        memset(&p->diagnostic_nodes[0], 0, sizeof(*p->diagnostic_nodes));
        p->diagnostic_node_count = 1;
    }
    if (p->diagnostic_node_count == 4096)
        return;
    p->diagnostic_nodes[p->diagnostic_node_count].prev = p->diagnostic_current;
    p->diagnostic_nodes[p->diagnostic_node_count].act =
        static_cast<uint8_t>(act);
    memcpy(p->diagnostic_nodes[p->diagnostic_node_count].name, q, n);
    p->diagnostic_nodes[p->diagnostic_node_count].name[n] = 0;
    p->diagnostic_enabling_count += act != pp::DiagPragmaIgnored;
    diag_pragma_state_push(p, p->diagnostic_node_count++, loc);
}

/* the state at loc: the last transition before it in its file, else the one its file was
   entered in (clang's DiagStateMap) */
static uint32_t diag_pragma_state_at(const pp::Context *p, uint32_t loc)
{
    const pp::FileEntry *e = pp::location_file_entry(p, loc);

    if (!e || loc - e->location_base > e->lex_file->size)
        return p->diagnostic_current;
    for (uint32_t i = p->diagnostic_transition_count; i-- > 0;)
        if (p->diagnostic_transitions[i].loc >= e->location_base &&
            p->diagnostic_transitions[i].loc < loc)
            return p->diagnostic_transitions[i].st;
    return e->diagnostic_state;
}

/* leaving file fe: a state it changed holds in the includer from the #include on (clang) */
VPRIV void diag_pragma_file_end(pp::Context *p, uint32_t fe)
{
    const pp::FileEntry *e = &p->files[fe];

    if (e->included_from &&
        p->diagnostic_current != diag_pragma_state_at(p, e->included_from + 1))
        diag_pragma_state_push(p, p->diagnostic_current, e->included_from + 1);
}

/* the command line's st (0 off, 1 warning, 2 error) under the pragmas in force at loc;
   clang: "warning" is a warning, also under -Werror and -Werror=flag */
static int diag_pragma_level(const pp::Context *p, int st, const char *flag,
                             const char *const *groups, uint32_t loc)
{
    for (uint32_t s = diag_pragma_state_at(p, loc); s;
         s = p->diagnostic_nodes[s].prev) {
        const char *n = p->diagnostic_nodes[s].name;
        bool hit = !strcmp(n, flag) || !strcmp(n, "everything");

        for (int g = 0; !hit && groups && groups[g]; g++)
            hit = !strcmp(n, groups[g]);
        if (hit) {
            if (p->diagnostic_nodes[s].act == pp::DiagPragmaIgnored) {
                return 0;
            }
            if (p->diagnostic_nodes[s].act == pp::DiagPragmaError) {
                return 2;
            }
            return 1;
        }
    }
    return st;
}

int diag_pragma_count(const pp::Context *p)
{
    return static_cast<int>(p->diagnostic_transition_count);
}

const char *const *diag_warning_arguments(const pp::Context *p, int *n)
{
    *n = p->options->nwargs;
    return p->options->wargs;
}

const uint32_t *diag_warning_enabled_count_reference(const pp::Context *p)
{
    return &p->diagnostic_enabling_count;
}

/* the command line's state of flag; *w: -w (no pragma turns it on) */
static int diag_warning_state_compute(const pp::Context *p, const char *flag,
                                      bool on, const char *const *groups,
                                      bool *w, bool deferr)
{
    bool err = deferr, allerr = false, noerr = false;

    *w = false;

    for (int i = 0; i < p->options->nwargs; i++) {
        const char *a = p->options->wargs[i];
        bool no = !strncmp(a, "-Wno-", 5);
        const char *n = a + (no ? 5 : 2);
        bool hit;

        if (!strcmp(a, "-w")) {
            if (!deferr)
                on = false;
            continue;
        }
        if (!strcmp(a, "-Werror")) {
            allerr = true;
            continue;
        }
        if (!strcmp(a, "-Wno-error")) {
            allerr = false;
            continue;
        }
        if (!strncmp(n, "error=", 6)) {
            bool g = !strcmp(n + 6, flag);

            for (int k = 0; !g && groups && groups[k];
                 k++) /* clang: -Werror=GROUP too */
                g = !strcmp(n + 6, groups[k]);
            if (g) {
                if (no)
                    noerr = true, err = false;
                else
                    err = true, on = true, noerr = false;
            }
            continue;
        }
        hit = !strcmp(n, flag) || !strcmp(n, "everything");
        for (int g = 0; !hit && groups && groups[g]; g++)
            hit = !strcmp(n, groups[g]);
        if (hit) {
            on = !no;
            if (deferr && no)
                err = false;
        }
    }
    for (int i = 0; i < p->options->nwargs; i++)
        if (!strcmp(p->options->wargs[i], "-w")) {
            *w = true;
            if (!deferr || !(err || (allerr && !noerr)))
                return 0;
        }
    if (!on)
        return 0;
    if (err || (allerr && !noerr)) {
        return 2;
    }
    return 1;
}

int diag_warning_state(const pp::Context *p, const char *flag, bool on,
                       const char *const *groups)
{
    bool w;

    return diag_warning_state_compute(p, flag, on, groups, &w, false);
}

VPRIV void diag_warning_cache_fill(pp::Context *p)
{
    static constexpr const char *const g[] = {"pedantic", nullptr};

    p->warning_cache_options = p->options;
    p->warning_cache[pp::PpWarningC2y] =
        pp::diag_warning_state(p, "c2y-extensions", false, g) != 0;
    p->warning_cache[pp::PpWarningVariadicMacro] =
        pp::diag_warning_state(p, "variadic-macros", false, g) != 0;
    p->warning_cache[pp::PpWarningKeywordMacro] =
        pp::diag_warning_state(p, "keyword-macro", false, g) != 0;
    p->warning_cache[pp::PpWarningUndef] =
        pp::diag_warning_state(p, "undef", false, nullptr) != 0;
    p->warning_cache[pp::PpWarningUnusedMacros] =
        pp::diag_warning_state(p, "unused-macros", false, nullptr) != 0;
}

/* the level a warning of flag is reported at at loc: DIAG_LEVEL_WARNING, DIAG_LEVEL_ERROR (-Werror), or -1 (off) */
int diag_warning_level(pp::Context *p, const char *flag, bool on,
                       const char *const *groups, uint32_t loc)
{
    bool w;
    int st = diag_warning_state_compute(p, flag, on, groups, &w, false);

    if (p->diagnostic_transition_count && loc != UINT32_MAX && !w) [[unlikely]]
        st = diag_pragma_level(p, st, flag, groups, loc);
    if (!st || (loc != UINT32_MAX && pp::location_is_in_system_header(p, loc)))
        return -1;
    if (st == 2) {
        return pp::DiagLevelError;
    }
    return pp::DiagLevelWarning;
}

/* A recoverable error: its default severity survives -w/-Wno-error, but
 * named warning controls and diagnostic pragmas may downgrade or suppress it. */
int diag_error_level(pp::Context *p, const char *flag,
                     const char *const *groups, uint32_t loc)
{
    bool w;
    int st = diag_warning_state_compute(p, flag, true, groups, &w, true);

    if (p->diagnostic_transition_count && loc != UINT32_MAX) [[unlikely]]
        st = diag_pragma_level(p, st, flag, groups, loc);
    if (!st || (st != 2 && (w || (loc != UINT32_MAX &&
                                  pp::location_is_in_system_header(p, loc)))))
        return -1;
    if (st == 2) {
        return pp::DiagLevelError;
    }
    return pp::DiagLevelWarning;
}

/* any #pragma clang diagnostic changed a flag's state: per-location answers can differ */
int diag_pragma_active(const pp::Context *p)
{
    return p->diagnostic_transition_count != 0;
}

int diag_warning_error_named(const pp::Context *p, const char *flag,
                             const char *const *groups)
{
    int r = 0;

    for (int i = 0; i < p->options->nwargs; i++) {
        const char *a = p->options->wargs[i], *n;
        bool hit;

        if (!strncmp(a, "-Werror=", 8))
            n = a + 8;
        else if (!strncmp(a, "-Wno-error=", 11))
            n = a + 11;
        else
            continue;
        hit = !strcmp(n, flag);
        for (int g = 0; !hit && groups && groups[g]; g++)
            hit = !strcmp(n, groups[g]);
        if (hit) {
            if (a[2] == 'e') {
                r = 1;
            } else {
                r = -1;
            }
        }
    }
    return r;
}

bool diag_warning_report(pp::Context *p, const char *flag, bool on,
                         const char *const *groups, pp::DiagInfo *di,
                         const char *fmt, ...)
{
    pp::diag_report_site_pc = port::return_address();
    int lv = pp::diag_warning_level(p, flag, on, groups, di->loc);
    pp::DiagRecord *d;
    va_list ap;

    if (lv < 0)
        return false;
    va_start(ap, fmt);
    d = pp::diag_record_begin_va(p, lv, di->loc, fmt, ap);
    va_end(ap);
    pp::diag_record_flag_set(d, flag);
    d->werror = lv == pp::DiagLevelError;
    for (int i = 0; i < di->nr; i++)
        pp::diag_record_label_add(p, d, di->r[i].b, di->r[i].e, nullptr);
    for (int i = 0; i < di->nfx; i++)
        pp::diag_record_fixit_add(p, d, di->fx[i].b, di->fx[i].e, di->fx[i].s,
                                  di->fx[i].app);
    pp::diag_record_macro_set(d, di->ms, di->mlen);
    pp::diag_record_emit(p, d);
    return true;
}

} // namespace pp
