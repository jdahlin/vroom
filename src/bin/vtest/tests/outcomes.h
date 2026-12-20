#pragma once

#include <array>
#include <signal.h>
#include <stdlib.h>
#include <unistd.h>

namespace vtest_suite
{

struct OutcomeProbe {
    const char *id = nullptr;
    const char *expected = nullptr;
    const char *(*run)() = nullptr;
    int timeout_ms = 0;
};

/* Canonical order matters to the fail-fast test. Only the acceptance suite reads expected. */
inline constexpr std::array outcome_probes = {
    OutcomeProbe{.id = "pass-1",
                 .expected = "PASS",
                 .run = []() -> const char * { return nullptr; }},
    OutcomeProbe{.id = "pass-2",
                 .expected = "PASS",
                 .run = []() -> const char * { return nullptr; }},
    OutcomeProbe{.id = "pass-3",
                 .expected = "PASS",
                 .run = []() -> const char * { return nullptr; }},
    OutcomeProbe{.id = "fail-1",
                 .expected = "FAIL",
                 .run = [] { return "fails on purpose"; }},
    OutcomeProbe{.id = "fail-2",
                 .expected = "FAIL",
                 .run = [] { return "fails on purpose"; }},
    OutcomeProbe{.id = "crash-segv",
                 .expected = "CRASH",
                 .run = []() -> const char * {
                     raise(SIGSEGV);
                     return nullptr;
                 }},
    OutcomeProbe{.id = "crash-abort",
                 .expected = "CRASH",
                 .run = []() -> const char * { abort(); }},
    OutcomeProbe{.id = "exit-3",
                 .expected = "ERROR",
                 .run = []() -> const char * { exit(3); }},
    OutcomeProbe{.id = "hang-1",
                 .expected = "TIMEOUT",
                 .run = []() -> const char * {
                     for (;;)
                         pause();
                 },
                 .timeout_ms = 2000},
};

} // namespace vtest_suite
