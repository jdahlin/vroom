/*
 * A function through VIR (PLAN-vir.md): the VIR walker builds it
 * (codegen/vir/preir.h); what it cannot build is emitted as before (X8).
 *
 * VIR is the default code generator: cc_options.optimize.vir (driver/optimization.cpp,
 * doc/OPTIMIZATION.md).  The developer's aids, cc_options.vir_aid:
 *   -fno-vir-lower         build VIR, then emit the function as before
 *   -fvir-verify           run the verifier on it (failures to stderr)
 *   -fvir-dump             print it to stderr
 *   -fvir-report           one line per function to stderr: built, lowered, or why not
 *   -fvir-check            the allocation checker runs after the allocator
 *   -fvir-functions=FILE   only the functions named in FILE, one per line, are
 *                          lowered (bisecting)
 *   -fvir-stats            per TU, on stderr, how many functions went through VIR
 *                          and why the others did not (reasons: failure.h); see
 *                          virbuild_statistics_print
 *   -fvir-passes=ITEMS     time, leave out or check the builder's passes by name
 *                          (pass-table.c); its lines are printed with -fvir-stats's
 */
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include "pass-table.h"
#include "port/performance-counters.h"
#include "common/span.h"

/* every reason VIR gives up on a function (failure.h); vfail points at a message of this table */
const virbuild_failure_info virbuild_failure_table[VIRBUILD_FAILURE_COUNT] = {
#define X(name, message) {#name, message},
    VIRBUILD_FAILURES(X)
#undef X
};

/* the reason whose message `why` is; none: the walker's own diagnostic, or what `other` says */
static int virbuild_failure_find(const char *why)
{
    for (int k = 0; k < VIRBUILD_FAILURE_COUNT; k++)
        if (virbuild_failure_table[k].message == why)
            return k;
    return -1;
}

/* -fvir-stats: count one failed function; the first of each reason is kept as its example */
static void virbuild_failure_note(codegen_context *e, uint32_t s,
                                  const char *why, virbuild_failure other,
                                  const char *detail)
{
    codegen_unit *E = e->unit;
    int k;

    if (!E->vir_statistics)
        return;
    k = virbuild_failure_find(why);
    if (k <
        0) { /* a diagnostic of the shared walker or emitter: its format (a literal) is the detail */
        k = other;
        if (why) {
            detail = why;
        } else {
            detail = "";
        }
    }
    pthread_mutex_lock(&E->diagnostic_mutex);
    if (!E->vir_failures[k].count++) {
        E->vir_failures[k].sym = s;
        const char *selected;
        if (detail) {
            selected = detail;
        } else {
            selected = "";
        }
        snprintf(E->vir_failures[k].detail, sizeof E->vir_failures[k].detail,
                 "%s", selected);
    }
    pthread_mutex_unlock(&E->diagnostic_mutex);
}

/*
 * -fvir-stats, after a TU's code is generated (stderr, parsed by bench/vir-failures.py):
 *   vcc vir: attempted=N lowered=N built=N fallback=N
 *   vcc vir-failure: reason=NAME count=N example=FUNCTION detail=TEXT-TO-END-OF-LINE
 * attempted: functions the VIR builder was started on; lowered: emitted from
 * VIR; built: built but, with -fno-vir-lower, not lowered; fallback: the
 * direct emitter compiled them, one reason each.  Reasons are listed most
 * frequent first.
 */
VPRIV void virbuild_statistics_print(codegen_unit *E)
{
    uint64_t fell = 0;
    int ord[VIRBUILD_FAILURE_COUNT], n = 0;

    for (int k = 0; k < VIRBUILD_FAILURE_COUNT; k++)
        if (E->vir_failures[k].count) {
            int j = n++;

            fell += E->vir_failures[k].count;
            while (j > 0 &&
                   E->vir_failures[ord[j - 1]].count < E->vir_failures[k].count)
                ord[j] = ord[j - 1], j--;
            ord[j] = k;
        }
    fprintf(stderr,
            "vcc vir: attempted=%llu lowered=%llu built=%llu fallback=%llu\n",
            (unsigned long long)E->vir_attempted,
            (unsigned long long)E->vir_lowered,
            (unsigned long long)E->vir_built,
            static_cast<unsigned long long>(fell));
    fprintf(stderr,
            "vcc vir-cost: build_ok=%llu lower_ok=%llu build_failed=%llu "
            "lower_failed=%llu\n",
            (unsigned long long)E->vir_cost_build_ok,
            (unsigned long long)E->vir_cost_lower_ok,
            (unsigned long long)E->vir_cost_build_failed,
            (unsigned long long)E->vir_cost_lower_failed);
    for (auto entry : common::vspan(ord, n)) {
        int k = entry;
        const common::vident *id =
            &common::intern_ents
                [E->compile_context->syms[E->vir_failures[k].sym].name];

        fprintf(stderr,
                "vcc vir-failure: reason=%s count=%u example=%.*s detail=%s\n",
                virbuild_failure_table[k].name,
                (unsigned)E->vir_failures[k].count, static_cast<int>(id->len),
                id->s, E->vir_failures[k].detail);
    }
    virbuild_pass_stats_print(E);
}

/* what virbuild_function_try does with a function */
enum {
    VIRBUILD_MODE_BUILD = 1,
    VIRBUILD_MODE_VERIFY = 2,
    VIRBUILD_MODE_DUMP = 4,
    VIRBUILD_MODE_REPORT = 8,
    VIRBUILD_MODE_LOWER = 16,
};

static int virbuild_mode_get(const cc::Options *o)
{
    const cc::VirAids *v = &o->vir_aid;

    if (!o->optimize.vir)
        return 0;
    return VIRBUILD_MODE_BUILD | (v->verify ? VIRBUILD_MODE_VERIFY : 0) |
           (v->dump ? VIRBUILD_MODE_DUMP : 0) |
           (v->report ? VIRBUILD_MODE_REPORT : 0) |
           (v->build_only ? 0 : VIRBUILD_MODE_LOWER);
}

static void virbuild_function_name_get(codegen_context *e, uint32_t s, char *o,
                                       size_t n)
{
    const common::vident *id =
        &common::intern_ents[e->compile_context->syms[s].name];

    snprintf(o, n, "%.*s", static_cast<int>(id->len), id->s);
}

/* -fvir-functions=FILE, read once per TU (tu.c): the names between newlines; a file that cannot be
   read fails the job */
VPRIV void virbuild_function_list_read(codegen_unit *E, const char *path)
{
    FILE *fp = fopen(path, "r");
    size_t n = 0, cap = 1 << 16, k;
    char *list;

    if (!fp)
        common::job_fail_errno(path);
    list = static_cast<char *>(malloc(cap + 2));
    if (!list)
        common::out_of_memory();
    list[n++] = '\n';
    while ((k = fread(list + n, 1, cap - n, fp)) > 0) {
        n += k;
        if (n == cap &&
            !(list = static_cast<char *>(realloc(list, (cap *= 2) + 2))))
            common::out_of_memory();
    }
    fclose(fp);
    list[n++] = '\n';
    list[n] = 0;
    E->vir_function_list = list;
}

/* the function is named in -fvir-functions' file (or there is none) */
static bool virbuild_function_is_listed(codegen_context *e, uint32_t s)
{
    char nm[130];

    if (!e->unit->vir_function_list)
        return true;
    nm[0] = '\n';
    virbuild_function_name_get(e, s, nm + 1, sizeof nm - 2);
    strcat(nm, "\n");
    return strstr(e->unit->vir_function_list, nm) != nullptr;
}

VPRIV bool virbuild_is_enabled(const cc::Options *o)
{
    return (virbuild_mode_get(o) & VIRBUILD_MODE_LOWER) != 0;
}

VPRIV bool virbuild_function_try(codegen_context *e, uint32_t s)
{
    int m = virbuild_mode_get(e->unit->options);
    char nm[128] = "";
    bool
        timed; /* -fvir-passes=time: the build and the lowering are rows of its statistic */
    uint32_t npass;
    port::Perf t0 = {0, 0};

    if (!m || WASM(e->compile_context))
        return false;
    e->vir_try = true;
    e->vir_failure_reason = nullptr;
    if (e->vir_builder)
        e->vir_builder->failure_detail[0] = 0;
    if (e->unit->vir_statistics)
        e->unit->vir_attempted++;
    timed = e->unit->vir_statistics && e->unit->vir_pass_switch.time;
    virbuild_pass_list(&npass);
    port::Perf c0 = e->unit->vir_statistics ? port::performance_now()
                                            : VCC_LITERAL(port::Perf, 0, 0),
               c1;
    if (timed)
        t0 = port::performance_now();
    {
        int novtag =
            e->volatile_untag_depth; /* (a bail out of a volatile access leaves it raised) */

        virbuild_eh_function_begin(e);
        virbuild_walk_function_emit(e, s);
        e->volatile_untag_depth = novtag;
    }
    if (timed)
        virbuild_pass_note(
            e->unit, VIRBUILD_PASS_ROW_BUILD(npass),
            port::performance_subtract(port::performance_now(), t0).ins);
    e->vir_try = false;
    if (m & (VIRBUILD_MODE_REPORT | VIRBUILD_MODE_DUMP))
        virbuild_function_name_get(e, s, nm, sizeof nm);
    c1 = e->unit->vir_statistics ? port::performance_now()
                                 : VCC_LITERAL(port::Perf, 0, 0);
    if (e->vir_failure_reason) {
        if (e->unit->vir_statistics)
            e->unit->vir_cost_build_failed += c1.ins - c0.ins;
        virbuild_failure_note(e, s, e->vir_failure_reason,
                              VIRBUILD_FAILURE_emitter_error,
                              e->vir_builder->failure_detail);
        const char *separator = "";

        if (e->vir_builder->failure_detail[0])
            separator = ": ";
        if (m & VIRBUILD_MODE_REPORT)
            fprintf(stderr, "vir: %s: no: %s%s%s (%llu instructions)\n", nm,
                    e->vir_failure_reason, separator,
                    e->vir_builder->failure_detail,
                    static_cast<unsigned long long>(
                        e->unit->vir_statistics ? c1.ins - c0.ins : 0));
        return false;
    }
    {
        virbuild_context *V = e->vir_builder;
        common::Buffer b = {nullptr};
        uint32_t nerr = 0;

        if (m & VIRBUILD_MODE_VERIFY) {
            nerr = vir::verify(&V->f, nullptr, &b, 10);
            if (nerr)
                fprintf(stderr, "vir: %s: %u verifier failures:\n%.*s",
                        nm[0] ? nm : "?", nerr, static_cast<int>(b.n),
                        b.p ? static_cast<char *>(b.p) : "");
            b.n = 0;
        }
        if (m & VIRBUILD_MODE_DUMP) {
            vir::print_function(&b, nullptr, &V->f);
            const char *selected;
            if (nm[0]) {
                selected = nm;
            } else {
                selected = "?";
            }
            const char *selected_2;
            if (b.p) {
                selected_2 = static_cast<char *>(b.p);
            } else {
                selected_2 = "";
            }
            fprintf(stderr, "; %s\n%.*s", selected, static_cast<int>(b.n),
                    selected_2);
        }
        if (m & VIRBUILD_MODE_REPORT)
            fprintf(stderr, "vir: %s: built, %u instructions, %u blocks%s\n",
                    nm, V->f.insn_count, V->f.block_count,
                    nerr ? ", INVALID" : "");
        free(b.p);
        if (nerr) {
            char n[16];

            snprintf(n, sizeof n, "%u", nerr);
            e->vir_failure_reason = VIRBUILD_FAILURE(verifier_rejected);
            snprintf(V->failure_detail, sizeof V->failure_detail, "%u failures",
                     nerr);
            virbuild_failure_note(e, s, VIRBUILD_FAILURE(verifier_rejected),
                                  VIRBUILD_FAILURE_verifier_rejected, n);
        }
        if ((m & VIRBUILD_MODE_LOWER) && !nerr &&
            !virbuild_function_is_listed(e, s))
            m &= ~VIRBUILD_MODE_LOWER;
        if ((m & VIRBUILD_MODE_LOWER) && !nerr) {
            const char *why;

            bool ok;

            V->failure_detail[0] = 0;
            if (timed)
                t0 = port::performance_now();
            if (CODEGEN_IS_X64(e->compile_context))
                ok = x64_vir_function_lower(e, s, &why);
            else
                ok = a64_vir_function_lower(e, s, &why);
            if (timed)
                virbuild_pass_note(
                    e->unit, VIRBUILD_PASS_ROW_LOWER(npass),
                    port::performance_subtract(port::performance_now(), t0)
                        .ins);
            if (e->unit->vir_statistics) {
                port::Perf c2 = port::performance_now();

                if (ok)
                    e->unit->vir_cost_build_ok += c1.ins - c0.ins,
                        e->unit->vir_cost_lower_ok += c2.ins - c1.ins;
                else
                    e->unit->vir_cost_lower_failed += c2.ins - c0.ins;
            }
            if (ok) {
                if (e->unit->vir_statistics)
                    e->unit->vir_lowered++;
                if (m & VIRBUILD_MODE_REPORT)
                    fprintf(stderr, "vir: %s: lowered, %u spills\n", nm,
                            V->allocation.statistics.spills);
                return true;
            }
            e->vir_failure_reason = why;
            virbuild_failure_note(e, s, why, VIRBUILD_FAILURE_lowering_failed,
                                  V->failure_detail);
            if (m & VIRBUILD_MODE_REPORT)
                fprintf(stderr, "vir: %s: not lowered: %s%s%s\n", nm, why,
                        V->failure_detail[0] ? ": " : "", V->failure_detail);
        } else if (!nerr && e->unit->vir_statistics)
            e->unit->vir_built++;
    }
    return false;
}

/* a function through VIR; what VIR cannot compile is an error naming the function and the reason */
namespace codegen
{
VPRIV void virbuild_function_compile(codegen_context *e, uint32_t s)
{
    if (virbuild_function_try(e, s))
        return;
    const char *why = e->vir_failure_reason;
    if (why == VIRBUILD_FAILURE(emitter_error))
        return; /* the walker reported it */
    if (!why)
        why = VIRBUILD_FAILURE(build_failed);
    const char *detail = "";
    const char *separator = "";
    if (e->vir_builder && e->vir_builder->failure_detail[0]) {
        detail = e->vir_builder->failure_detail;
        separator = ": ";
    }
    const common::vident *id =
        &common::intern_ents[e->compile_context->syms[s].name];
    codegen_error_report(e, e->compile_context->syms[s].loc,
                         "cannot compile function '%.*s': %s%s%s",
                         static_cast<int>(id->len), id->s, why, separator,
                         detail);
}
} // namespace codegen
