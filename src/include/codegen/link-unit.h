/*
 * link-unit.h: a unit in an object, compiled at link time (doc/PLAN-lto.md): what v++ -c -flto writes in place of
 * the unit's code, in the section .vroom.unit, and what the link reads.
 *
 * It is for the compiler that wrote it: a header refuses any other's, and what is damaged.  Behind the header are
 * the job that the unit's compile is run by again; what it offers other units (codegen/link-exports.h); and
 * the file, line and column of each source location the unit names (-g), and the unit (codegen_built_unit_write).
 * All but the job are squeezed (common/zero-squeeze.h).
 */
#ifndef VCC_CODEGEN_LINK_UNIT_H
#define VCC_CODEGEN_LINK_UNIT_H

#include <stddef.h>
#include <stdint.h>
#include <string_view>

#include "codegen/link-exports.h"
#include "common/hash-table.h"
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
    /* the section, checked, and what it offers; null, or what is wrong */
    const char *open(const char *bytes, size_t size);
    /* the unit itself, which only its own compile needs; null, or what is wrong */
    const char *expand();
    /* ... which goes when that is done; the exports stay for the others */
    void shrink();
    void close();
    /* the compile's job, as the driver wrote it (Options::link_job) */
    std::string_view job() const
    {
        return job_bytes;
    }
    const LinkExports &exports() const
    {
        return offered;
    }
    /* what the units were compiled with, but for where their files are: functions are taken across equal ones */
    uint64_t options() const
    {
        return options_hash;
    }
    /* the link's decisions, which read carries out */
    common::vector<LinkTake> takes;
    common::vector<uint8_t> given; /* by the numbers of exports() */
    /* ... the names that the image being linked defines (ld::LinkUnitSymbol::is_in_image), of all its units */
    const common::unordered_set<common::StringKey> *in_image = nullptr;
    /* the unit for the code generator, opened with the options its job gives; null, or what is wrong */
    const char *read(pp::Context *p, const cc::Options *o, cc::Unit **unit);

  private:
    static bool describe(void *context, uint32_t location, const char **name,
                         uint32_t *line, uint32_t *column);
    std::string_view job_bytes, squeezed, image;
    uint64_t options_hash = 0;
    size_t places_size = 0, unit_size = 0;
    LinkExports offered;
    char *expanded = nullptr; /* what image and files are in */
    common::vector<LinkUnitPlace> places;
    common::vector<const char *> files;
};

/* c, which the front end has built, as an object for the link (Options::link_job) in place of its code: the
   errors */
int link_unit_emit(cc::Unit *c);
/* ... of a unit that codegen_unit_reduce is done with */
int link_unit_write(cc::Unit *c);

} // namespace codegen

#endif
