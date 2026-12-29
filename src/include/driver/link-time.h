/*
 * link-time.h: the compiler of a link's units (doc/PLAN-lto.md), for a program that links: it gives
 * link_units_compile to the linker (ld::units_compile).
 */
#ifndef VCC_DRIVER_LINK_TIME_H
#define VCC_DRIVER_LINK_TIME_H

#include <stdio.h>

#include "ld/ld.h"

namespace codegen
{
class LinkUnit;
} // namespace codegen

namespace driver
{

/* a job whose source is a unit of -flto, and whose object is for the link (Environment::link_time) */
struct LinkTimeJob {
    codegen::LinkUnit *unit;
    const char *path; /* the object it is in, for diagnostics */
    uint8_t *object;  /* malloc'ed */
    size_t object_size;
};

/* native objects of the units, on the thread pool; ld::UnitsCompile */
bool link_units_compile(ld::LinkUnit *units, uint32_t count, FILE *err);

} // namespace driver

#endif
