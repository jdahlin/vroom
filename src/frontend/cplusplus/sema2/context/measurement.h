/*
 * measurement.h: -fcxx-sema2-statistics's interval (doc/PLAN-sema2.md,
 * "Measurements"): the seconds and instructions of analysis, summed over
 * the declarations as the parser hands them over (the parse between them
 * is not counted), before any statistics are written and before lowering.  Without the option nothing is sampled.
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
    }
    /* an interval of analysis starts here: a declaration as the parser
       hands it over */
    void start()
    {
        if (!wanted)
            return;
        started = port::clock_seconds();
        counted = port::performance_now();
        heap_before = heap_calls.load(std::memory_order_relaxed);
    }
    /* ... and ends here: the totals grow by it */
    void stop()
    {
        if (!wanted)
            return;
        instructions +=
            port::performance_subtract(port::performance_now(), counted).ins;
        seconds += port::clock_seconds() - started;
        allocations += heap_calls.load(std::memory_order_relaxed) - heap_before;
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
