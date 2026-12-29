/*
 * The instruction forms a suite's sources cover: the (op, type, flags) triples of the VIR units its dumps contain.
 * --coverage FILE (with -j 1) makes vir-roundtrip and vir-run-check write the sources that add a triple no earlier
 * source has, as the rows of their corpus headers (vir-roundtrip-corpus-*.h, vir-run-check-corpus-darwin.h); the suites then run just those (--full: every source).
 */
#ifndef VTEST_VIR_COVERAGE_H
#define VTEST_VIR_COVERAGE_H
#include <algorithm>
#include <array>
#include <stdint.h>
#include <string.h>
#include <utility>
#include "vir/module.h"

namespace vtest_suite
{

/* --coverage FILE (with -j 1): instead of judging, record which sources add an (op, type, flags) triple that
   no earlier source has, and write them as the rows of the suite's corpus header.  The suite itself runs that corpus
   (--full: every source) */
struct Coverage {
    std::array<uint64_t, 1 << 16> seen = {}; /* sorted */
    size_t seen_count = 0;
    std::array<const char *, 4096> chosen = {};
    size_t chosen_count = 0;
};
inline Coverage &coverage_state()
{
    static Coverage state;
    return state;
}

/* the triples of a dumped unit's text not in coverage_state().seen yet, added to it; whether there were any */
inline bool coverage_add(const char *text, size_t length)
{
    vir::Unit u = {.version = 0};
    vir::ParseError err{};
    bool added = false;

    vir::unit_init(&u);
    if (vir::parse(&u, text, length, &err)) {
        for (uint32_t i = 0; i < u.functions.size(); i++) {
            vir::Function f{};
            vir::function_load(&f, &u, i);
            for (uint32_t k = 0; k < f.insn_count; k++) {
                const vir::Insn &in = f.insns[k];
                uint64_t key =
                    static_cast<uint64_t>(std::to_underlying(in.op)) << 32 |
                    static_cast<uint64_t>(std::to_underlying(in.type)) << 16 |
                    in.flags;
                uint64_t *base = coverage_state().seen.data();
                uint64_t *at = std::lower_bound(
                    base, base + coverage_state().seen_count, key);
                if ((at == base + coverage_state().seen_count || *at != key) &&
                    coverage_state().seen_count <
                        coverage_state().seen.size()) {
                    memmove(at + 1, at,
                            static_cast<size_t>(
                                base + coverage_state().seen_count - at) *
                                sizeof *at);
                    *at = key;
                    coverage_state().seen_count++;
                    added = true;
                }
            }
        }
    }
    vir::unit_free(&u);
    return added;
}

} // namespace vtest_suite
#endif
