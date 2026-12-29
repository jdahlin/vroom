/*
 * link-unit.h: a unit in an object, compiled at link time (doc/PLAN-lto.md): what v++ -c -flto writes in place of
 * the unit's code, in the section .vroom.unit, and what the link reads.
 *
 * It is for the compiler that wrote it: a header refuses any other's, and what is damaged.  Behind the header are
 * the words the driver runs the unit's compile with again, the file, line and column of each source location the
 * unit names (-g), and the unit (codegen_built_unit_write), these two squeezed (common/zero-squeeze.h).
 */
#ifndef VCC_CODEGEN_LINK_UNIT_H
#define VCC_CODEGEN_LINK_UNIT_H

#include <stddef.h>
#include <stdint.h>
#include <string_view>

#include "common/vector.h"

namespace cc
{
struct Options;
struct Unit;
} // namespace cc
namespace pp
{
struct Context;
} // namespace pp

namespace codegen
{

/* where one of the front end's location numbers is */
struct LinkUnitPlace {
    uint32_t location, file, line, column;
};

/* a unit read from an object's section, whose bytes stay while it is used */
class LinkUnit
{
  public:
    /* the parts of the section, checked; null, or what is wrong */
    const char *open(const char *bytes, size_t size);
    void close();
    /* the driver's words, each with its NUL (Options::link_command) */
    std::string_view command() const
    {
        return words;
    }
    /* the unit for the code generator, opened with the options its command gives; null, or what is wrong */
    const char *read(pp::Context *p, const cc::Options *o, cc::Unit **unit);

  private:
    static bool describe(void *context, uint32_t location, const char **name,
                         uint32_t *line, uint32_t *column);
    std::string_view words, image;
    char *expanded = nullptr; /* what image and files are in */
    common::vector<LinkUnitPlace> places;
    common::vector<const char *> files;
};

/* c, which the front end has built, as an object for the link (Options::link_command) in place of its code: the
   errors */
int link_unit_emit(cc::Unit *c);

} // namespace codegen

#endif
