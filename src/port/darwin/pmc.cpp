/*
 * pmc: Apple PMU counters (cycles, L1D misses, TLB misses, mispredicts)
 * for the calling thread, through the private kperf frameworks, as in
 * Instruments' CPU Counters.  Needs root (kpc_force_all_ctrs_set).
 */
#ifdef __APPLE__
#include <array>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port/darwin/pmc.h"

namespace port
{

/* (kperf's own types, known only by address) */
struct KpepDatabase;
struct KpepConfig;
struct KpepEvent;

static constexpr uint32_t counters_max = 32; /* KPC_MAX */

static int (*kpc_force_all_ctrs_set)(int);
static int (*kpc_set_config)(uint32_t, uint64_t *);
static int (*kpc_set_counting)(uint32_t);
static int (*kpc_set_thread_counting)(uint32_t);
static int (*kpc_get_thread_counters)(uint32_t, uint32_t, uint64_t *);
static int (*kpep_db_create)(const char *, KpepDatabase **);
static int (*kpep_db_event)(KpepDatabase *, const char *, KpepEvent **);
static int (*kpep_config_create)(KpepDatabase *, KpepConfig **);
static int (*kpep_config_force_counters)(KpepConfig *);
static int (*kpep_config_add_event)(KpepConfig *, KpepEvent **, uint32_t,
                                    uint32_t *);
static int (*kpep_config_kpc_classes)(KpepConfig *, uint32_t *);
static int (*kpep_config_kpc_count)(KpepConfig *, size_t *);
static int (*kpep_config_kpc_map)(KpepConfig *, size_t *, size_t);
static int (*kpep_config_kpc)(KpepConfig *, uint64_t *, size_t);

std::array<const char *, PmcN> pmc_names = {
    "FIXED_CYCLES",
    "FIXED_INSTRUCTIONS",
    "L1D_CACHE_MISS_LD_NONSPEC",
    "L1D_CACHE_MISS_ST_NONSPEC",
    "L1D_TLB_MISS_NONSPEC",
    "L2_TLB_MISS_DATA",
};
int pmc_n = 6;
static std::array<size_t, counters_max> map;
static std::array<bool, PmcN> have;

/* *function: the function name of the library; false when it has none */
template <class Function>
static bool symbol_load(void *library, const char *name, Function **function)
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): dlsym returns it so
    *function = reinterpret_cast<Function *>(dlsym(library, name));
    if (!*function)
        fprintf(stderr, "pmc: no %s\n", name);
    return *function != nullptr;
}

static bool functions_load()
{
    void *kperf = dlopen(
        "/System/Library/PrivateFrameworks/kperf.framework/kperf", RTLD_LAZY);
    void *data = dlopen(
        "/System/Library/PrivateFrameworks/kperfdata.framework/kperfdata",
        RTLD_LAZY);
    return kperf && data &&
           symbol_load(kperf, "kpc_force_all_ctrs_set",
                       &kpc_force_all_ctrs_set) &&
           symbol_load(kperf, "kpc_set_config", &kpc_set_config) &&
           symbol_load(kperf, "kpc_set_counting", &kpc_set_counting) &&
           symbol_load(kperf, "kpc_set_thread_counting",
                       &kpc_set_thread_counting) &&
           symbol_load(kperf, "kpc_get_thread_counters",
                       &kpc_get_thread_counters) &&
           symbol_load(data, "kpep_db_create", &kpep_db_create) &&
           symbol_load(data, "kpep_db_event", &kpep_db_event) &&
           symbol_load(data, "kpep_config_create", &kpep_config_create) &&
           symbol_load(data, "kpep_config_force_counters",
                       &kpep_config_force_counters) &&
           symbol_load(data, "kpep_config_add_event", &kpep_config_add_event) &&
           symbol_load(data, "kpep_config_kpc_classes",
                       &kpep_config_kpc_classes) &&
           symbol_load(data, "kpep_config_kpc_count", &kpep_config_kpc_count) &&
           symbol_load(data, "kpep_config_kpc_map", &kpep_config_kpc_map) &&
           symbol_load(data, "kpep_config_kpc", &kpep_config_kpc);
}

int pmc_init(const char *events)
{
    KpepDatabase *db = nullptr;
    KpepConfig *cfg = nullptr;
    std::array<uint64_t, counters_max> regs{};
    uint32_t classes = 0;
    size_t n = 0;

    if (!functions_load())
        return -1;
    if (kpc_force_all_ctrs_set(1)) {
        fprintf(stderr, "pmc: kpc_force_all_ctrs_set failed (run as root)\n");
        return -1;
    }
    if (kpep_db_create(nullptr, &db) || kpep_config_create(db, &cfg) ||
        kpep_config_force_counters(cfg))
        return -1;
    if (events &&
        strchr(events,
               '_')) { /* "EV1,EV2,...": the cycles + instructions first */
        char *l = strdup(events);
        char *t = nullptr;

        pmc_n = 2;
        while ((t = strsep(&l, ",")) && pmc_n < PmcN)
            if (*t)
                pmc_names[static_cast<size_t>(pmc_n++)] = t;
    }
    for (size_t i = 0; i < static_cast<size_t>(pmc_n); i++) {
        KpepEvent *ev = nullptr;

        if (kpep_db_event(db, pmc_names[i], &ev)) {
            fprintf(stderr, "pmc: no event %s\n", pmc_names[i]);
            continue;
        }
        if (kpep_config_add_event(cfg, &ev, 0, nullptr)) {
            fprintf(stderr, "pmc: cannot add %s\n", pmc_names[i]);
            continue;
        }
        have[i] = true;
    }
    if (kpep_config_kpc_classes(cfg, &classes) ||
        kpep_config_kpc_count(cfg, &n) ||
        kpep_config_kpc_map(cfg, map.data(), sizeof(map)) ||
        kpep_config_kpc(cfg, regs.data(), sizeof(regs)))
        return -1;
    if (kpc_set_config(classes, regs.data()) || kpc_set_counting(classes) ||
        kpc_set_thread_counting(classes)) {
        fprintf(stderr, "pmc: kpc_set_* failed\n");
        return -1;
    }
    return 0;
}

void pmc_read(uint64_t *v)
{
    std::array<uint64_t, counters_max> c{};
    size_t j = 0;

    kpc_get_thread_counters(0, counters_max, c.data());
    for (size_t i = 0; i < static_cast<size_t>(pmc_n); i++)
        v[i] = have[i] ? c[map[j++]] : 0;
}

} // namespace port
#else
/* Linux: no kperf; counters are not available (perf_event_open is a TODO) */
#include "port/darwin/pmc.h"
#include <stdint.h>

namespace port
{

std::array<const char *, PmcN> pmc_names = {"cycles", "instructions"};
int pmc_n = 2;

int pmc_init(const char *events)
{
    (void)events;
    return -1;
}
void pmc_read(uint64_t *v)
{
    for (int i = 0; i < PmcN; i++)
        v[i] = 0;
}

} // namespace port

#endif
