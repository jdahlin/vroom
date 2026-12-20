/*
 * measurement.h: -fcxx-sema2-statistics's interval (doc/PLAN-sema2.md,
 * "Measurements"): the seconds and instructions of analysis, from the first
 * declaration to the last, before any statistics are written and before
 * lowering.  Without the option nothing is sampled.
 */
#pragma once

#include <stdint.h>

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
    }
    /* the interval ends here */
    void stop()
    {
        if (!wanted)
            return;
        instructions =
            port::performance_subtract(port::performance_now(), counted).ins;
        seconds = port::clock_seconds() - started;
    }
    bool wanted;
    double seconds = 0;
    /* 0 where the counters are not readable */
    uint64_t instructions = 0;

  private:
    double started = 0;
    port::Perf counted{};
};

} // namespace cplusplus::sema2
