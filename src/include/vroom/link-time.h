/*
 * link-time.h: the compiler of a link's units (doc/PLAN-lto.md), for who links.
 *
 * Purpose: what CodegenSettings::at_link_time left to do.  A link of the library
 * has it by itself; a program that calls ld::ld_main gives it to ld::units_compiler.
 * Threads: compiles in the budget of port/task.h; the messages come from the
 * caller's thread, in the units' order.
 */
#ifndef VCC_VROOM_LINK_TIME_PUBLIC_H
#define VCC_VROOM_LINK_TIME_PUBLIC_H

#include <stdint.h>

#include "common/message.h"
#include "ld/ld.h"

namespace vroom
{

/* Native objects of the units; ld::UnitsCompile.  `context`: null, or a bool
   that becomes false as compile_run's shared_is_whole does */
[[nodiscard]] bool link_units_compile(void *context, ld::LinkUnit *units,
                                      uint32_t count,
                                      const common::MessageSink &messages);

} // namespace vroom
#endif
