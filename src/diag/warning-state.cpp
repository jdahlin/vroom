/* The warning state: `#pragma diagnostic`, the -W options and each warning's level. */
#include <array>
#include "diag-internal.h"
#include "port/cpu.h"

namespace diag
{

/* ---------------- #pragma clang/GCC diagnostic ---------------- */

enum { PragmaIgnored = 1, PragmaWarning, PragmaError };
/* the nodes, and the transitions, a unit can have */
constexpr uint32_t pragma_table_max = 4096;

/* a new state at loc (the current one + node n, or a popped one) */
static void pragma_state_push(diag::Engine *engine, uint32_t st, uint32_t loc)
{
    if (!engine->pragma_transitions)
        engine->pragma_transitions =
            static_cast<decltype(engine->pragma_transitions)>(
                common::region_alloc(engine->memory,
                                     pragma_table_max *
                                         sizeof(*engine->pragma_transitions)));
    if (engine->pragma_transition_count < pragma_table_max)
        engine->pragma_transitions[engine->pragma_transition_count].loc = loc,
        engine->pragma_transitions[engine->pragma_transition_count++].st = st;
    engine->pragma_state = st;
}

/* "push", "pop", "ignored|warning|error|fatal \"-Wflag\"" (after "clang diagnostic") */
void pragma_handle(diag::Engine *engine, const char *q, const char *e,
                   uint32_t loc)
{
    static const auto acts = std::to_array<const char *const>(
        {"ignored", "warning", "error", "fatal"});
    size_t n = 0;
    int act = 0;

    while (q < e && (*q == ' ' || *q == '\t'))
        q++;
    for (n = 0; q + n < e && ((q[n] >= 'a' && q[n] <= 'z') || q[n] == '_'); n++)
        ;
    if (n == 4 && !memcmp(q, "push", 4)) {
        if (engine->pragma_stack_depth < 64)
            engine->pragma_stack[engine->pragma_stack_depth++] =
                engine->pragma_state;
        return;
    }
    if (n == 3 && !memcmp(q, "pop", 3)) {
        if (engine
                ->pragma_stack_depth) /* (clang: "pragma diagnostic pop could not pop, no matching push") */
            pragma_state_push(
                engine, engine->pragma_stack[--engine->pragma_stack_depth],
                loc);
        return;
    }
    for (int i = 0; i < 4; i++)
        if (strlen(acts[static_cast<size_t>(i)]) == n &&
            !memcmp(q, acts[static_cast<size_t>(i)], n)) {
            if (i < 2) {
                act = i + 1;
            } else {
                act = diag::PragmaError;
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
    if (n >= sizeof(diag::PragmaNode::name) || (n > 3 && !memcmp(q, "no-", 3)))
        return;
    if (!engine->pragma_nodes) {
        engine->pragma_nodes =
            static_cast<diag::PragmaNode *>(common::region_alloc(
                engine->memory,
                pragma_table_max * sizeof(*engine->pragma_nodes)));
        memset(&engine->pragma_nodes[0], 0, sizeof(*engine->pragma_nodes));
        engine->pragma_node_count = 1;
    }
    if (engine->pragma_node_count == pragma_table_max)
        return;
    engine->pragma_nodes[engine->pragma_node_count].prev = engine->pragma_state;
    engine->pragma_nodes[engine->pragma_node_count].act =
        static_cast<uint8_t>(act);
    memcpy(engine->pragma_nodes[engine->pragma_node_count].name.data(), q, n);
    engine->pragma_nodes[engine->pragma_node_count].name[n] = 0;
    engine->pragma_enabling_count += act != diag::PragmaIgnored;
    pragma_state_push(engine, engine->pragma_node_count++, loc);
}

/* room for pragma_table_max elements in to's memory, the first count of them from's */
template <typename T>
static T *pragma_table_copy(const diag::Engine *to, const T *from, size_t count)
{
    if (!from)
        return nullptr;
    auto *copy = static_cast<T *>(
        common::region_alloc(to->memory, pragma_table_max * sizeof(T)));

    if (count)
        memcpy(copy, from, count * sizeof(T));
    return copy;
}

void pragma_state_copy(diag::Engine *to, const diag::Engine *from)
{
    to->pragma_nodes =
        pragma_table_copy(to, from->pragma_nodes, from->pragma_node_count);
    to->pragma_node_count = from->pragma_node_count;
    to->pragma_transitions = pragma_table_copy(to, from->pragma_transitions,
                                               from->pragma_transition_count);
    to->pragma_transition_count = from->pragma_transition_count;
    to->pragma_state = from->pragma_state;
    to->pragma_enabling_count = from->pragma_enabling_count;
    to->pragma_stack_depth = from->pragma_stack_depth;
    to->pragma_stack = from->pragma_stack;
}

/* the state at loc: the last transition before it in its file, else the one its file was
   entered in (clang's DiagStateMap) */
static uint32_t pragma_state_at(const diag::Engine *engine, uint32_t loc)
{
    diag::SourceFile e{};

    if (!engine->source->file(engine->source_context, loc, &e) ||
        loc - e.location_base > e.lex_file->size)
        return engine->pragma_state;
    for (uint32_t i = engine->pragma_transition_count; i-- > 0;)
        if (engine->pragma_transitions[i].loc >= e.location_base &&
            engine->pragma_transitions[i].loc < loc)
            return engine->pragma_transitions[i].st;
    return e.pragma_state;
}

/* a state the file changed holds in the includer from the #include on (clang) */
void pragma_file_end(diag::Engine *engine, uint32_t included_from)
{
    if (included_from &&
        engine->pragma_state != pragma_state_at(engine, included_from + 1))
        pragma_state_push(engine, engine->pragma_state, included_from + 1);
}

/* the command line's st (0 off, 1 warning, 2 error) under the pragmas in force at loc;
   clang: "warning" is a warning, also under -Werror and -Werror=flag */
static int pragma_level(const diag::Engine *engine, int st, const char *flag,
                        const char *const *groups, uint32_t loc)
{
    for (uint32_t s = pragma_state_at(engine, loc); s;
         s = engine->pragma_nodes[s].prev) {
        const char *n = engine->pragma_nodes[s].name.data();
        bool hit = !strcmp(n, flag) || !strcmp(n, "everything");

        for (int g = 0; !hit && groups && groups[g]; g++)
            hit = !strcmp(n, groups[g]);
        if (hit) {
            if (engine->pragma_nodes[s].act == diag::PragmaIgnored) {
                return 0;
            }
            if (engine->pragma_nodes[s].act == diag::PragmaError) {
                return 2;
            }
            return 1;
        }
    }
    return st;
}

int pragma_count(const diag::Engine *engine)
{
    return static_cast<int>(engine->pragma_transition_count);
}

const char *const *warning_arguments(const diag::Engine *engine, int *n)
{
    *n = engine->options->nwargs;
    return engine->options->wargs;
}

const uint32_t *warning_enabled_count_reference(const diag::Engine *engine)
{
    return &engine->pragma_enabling_count;
}

/* a warning -Werror leaves one (clang's DefaultWarnNoWerror: what the source
   says to its reader); -Werror=FLAG makes it an error */
static bool stays_warning(const char *flag)
{
    return !strcmp(flag, "#pragma-messages");
}

/* the command line's state of flag; *w: -w (no pragma turns it on) */
static int warning_state_compute(const diag::Engine *engine, const char *flag,
                                 bool on, const char *const *groups, bool *w,
                                 bool deferr)
{
    bool err = deferr, allerr = false, noerr = false;

    *w = false;

    for (int i = 0; i < engine->options->nwargs; i++) {
        const char *a = engine->options->wargs[i];
        bool no = !strncmp(a, "-Wno-", 5);
        const char *n = a + (no ? 5 : 2);
        bool hit = false;

        if (!strcmp(a, "-w")) {
            if (!deferr)
                on = false;
            continue;
        }
        if (!strcmp(a, "-Werror")) {
            allerr = !stays_warning(flag);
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
    for (int i = 0; i < engine->options->nwargs; i++)
        if (!strcmp(engine->options->wargs[i], "-w")) {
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

int warning_state(const diag::Engine *engine, const char *flag, bool on,
                  const char *const *groups)
{
    bool w = false;

    return warning_state_compute(engine, flag, on, groups, &w, false);
}

/* the level a warning of flag is reported at at loc: LevelWarning, LevelError (-Werror), or -1 (off) */
int warning_level(diag::Engine *engine, const char *flag, bool on,
                  const char *const *groups, uint32_t loc)
{
    bool w = false;
    int st = warning_state_compute(engine, flag, on, groups, &w, false);

    if (engine->pragma_transition_count && loc != UINT32_MAX && !w) [[unlikely]]
        st = pragma_level(engine, st, flag, groups, loc);
    if (!st ||
        (loc != UINT32_MAX && diag::location_is_in_system_header(engine, loc)))
        return -1;
    if (st == 2) {
        return diag::LevelError;
    }
    return diag::LevelWarning;
}

/* A recoverable error: its default severity survives -w/-Wno-error, but
 * named warning controls and diagnostic pragmas may downgrade or suppress it. */
int error_level(diag::Engine *engine, const char *flag,
                const char *const *groups, uint32_t loc)
{
    bool w = false;
    int st = warning_state_compute(engine, flag, true, groups, &w, true);

    if (engine->pragma_transition_count && loc != UINT32_MAX) [[unlikely]]
        st = pragma_level(engine, st, flag, groups, loc);
    if (!st ||
        (st != 2 && (w || (loc != UINT32_MAX &&
                           diag::location_is_in_system_header(engine, loc)))))
        return -1;
    if (st == 2) {
        return diag::LevelError;
    }
    return diag::LevelWarning;
}

/* any #pragma clang diagnostic changed a flag's state: per-location answers can differ */
int pragma_active(const diag::Engine *engine)
{
    return engine->pragma_transition_count != 0;
}

int warning_error_named(const diag::Engine *engine, const char *flag,
                        const char *const *groups)
{
    int r = 0;

    for (int i = 0; i < engine->options->nwargs; i++) {
        const char *a = engine->options->wargs[i], *n = nullptr;
        bool hit = false;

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

bool warning_report(diag::Engine *engine, const char *flag, bool on,
                    const char *const *groups, diag::Info *di, const char *fmt,
                    ...)
{
    diag::report_site_pc = port::return_address();
    int lv = diag::warning_level(engine, flag, on, groups, di->loc);
    diag::Record *d = nullptr;
    va_list ap;

    if (lv < 0)
        return false;
    va_start(ap, fmt);
    d = diag::record_begin_va(engine, lv, di->loc, fmt, ap);
    va_end(ap);
    diag::record_flag_set(d, flag);
    d->werror = lv == diag::LevelError;
    for (int i = 0; i < di->nr; i++)
        diag::record_label_add(engine, d, di->r[i].b, di->r[i].e, nullptr);
    for (int i = 0; i < di->nfx; i++)
        diag::record_fixit_add(engine, d, di->fx[i].b, di->fx[i].e, di->fx[i].s,
                               di->fx[i].app);
    diag::record_macro_set(d, di->ms, di->mlen);
    diag::record_emit(engine, d);
    return true;
}

} // namespace diag
