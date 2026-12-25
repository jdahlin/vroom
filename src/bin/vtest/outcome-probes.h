#pragma once
#include "suite.h"

namespace vtest_suite
{
struct OutcomeProbe {
    const char *file = nullptr;
    const char *id = nullptr;
    int (*run)() = nullptr;
    const char *expected = nullptr;
    int timeout_ms = 0;
};

const char *collect_outcome_probes(const Host &host,
                                   common::vector<OutcomeProbe> &probes);
} // namespace vtest_suite
