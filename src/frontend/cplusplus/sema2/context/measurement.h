/*
 * measurement.h: -fcxx-analysis-statistics's interval (doc/PLAN-sema2.md,
 * "Measurements"): the seconds and instructions of analysis, from the first
 * declaration to the last, before any statistics are written and before
 * lowering.  Without the option nothing is sampled.
 */
#pragma once

#include <stdint.h>

#include "frontend/cplusplus/owned.h"
#include "port/clock.h"
#include "port/performance-counters.h"

namespace cplusplus::sema2
{

class Measurement
{
  public:
    explicit Measurement(bool wanted) : wanted(wanted)
    {
        if (!wanted)
            return;
        started = port::clock_seconds();
        counted = port::performance_now();
        heap_before = heap_calls.load(std::memory_order_relaxed);
    }
    /* the interval ends here */
    void stop()
    {
        if (!wanted)
            return;
        instructions =
            port::performance_subtract(port::performance_now(), counted).ins;
        seconds = port::clock_seconds() - started;
        allocations = heap_calls.load(std::memory_order_relaxed) - heap_before;
    }
    bool wanted;
    double seconds = 0;
    /* 0 where the counters are not readable */
    uint64_t instructions = 0;
    /* the heap calls made (owned.h's heap_calls) */
    uint64_t allocations = 0;

  private:
    uint64_t heap_before = 0;
    double started = 0;
    port::Perf counted{};
};

} // namespace cplusplus::sema2
