/* The VLD_TIME=1 phase timer: wall time, counters and page faults per phase. */

#include "port/clock.h"
#include "port/resources.h"
#include "ld-internal.h"

namespace ld
{

/* ---------------- timing (VLD_TIME=1) ---------------- */

VPRIV long minor_fault_count()
{
    return static_cast<long>(port::resource_usage().minor_faults);
}
VPRIV double clock_now()
{
    return port::clock_seconds();
}
VPRIV void phase_time_report(ld::Context *ctx, const char *name)
{
    if (!ctx->timing.enabled)
        return;
    double t = ld::clock_now();
    port::Perf p = port::performance_now(),
               d = port::performance_subtract(p, ctx->timing.start_counters);
    long f = ld::minor_fault_count();
    fprintf(ctx->diagnostics.error_stream,
            "  %-28s %7.2f ms %8.1f M ins (main thread) %6ld faults\n", name,
            (t - ctx->timing.start_time) * 1e3, d.ins / 1e6,
            f - ctx->timing.start_faults);
    ctx->timing.start_time = t;
    ctx->timing.start_counters = p;
    ctx->timing.start_faults = f;
}

} // namespace ld
