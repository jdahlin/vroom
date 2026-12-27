/*
 * prefix-fact.h: what a C++ compile tells of its -include files when the
 * unit may not include them itself (driver::Environment::cxx_prefix_fact;
 * doc/PLAN-header-sharing.md, I2 and I3).  Facts alone: what they mean for
 * the compile's result is the caller's to decide.
 */
#pragma once
#include <cstdint>
namespace cplusplus
{
enum class PrefixFact : uint8_t {
    /* the unit's text includes the file `path`, itself or through a file it
       includes, before its token number `position` */
    Reached,
    /* ... having by then defined or undefined a macro whose name the file's
       text has, and which the file did not read as a macro (a read is
       MacroUsed's): the file was read without the unit's directive */
    ReachedAfterMacros,
    /* ... inside braces, or with a #pragma pack or visibility in effect:
       the file was read outside them */
    ReachedNested,
    /* the unit's declaration that begins at token `position` (UINT32_MAX:
       what is made at the unit's end, and the code) is what it is because
       of a declaration or definition in the file `path` */
    Depends,
    /* ... of a declaration in the file `path` or of the one the next
       Depends or DependsOrNext names: an entity that several files declare
       (a typedef of two headers), which the unit has from any of them */
    DependsOrNext,
    /* the macro `path` (its name) is read otherwise than without the
       -include files: by the unit, defined by a file it had not included by
       then; or by a file the unit reaches, which was read with the macro as
       a file the unit does not reach left it, or before a file that the
       unit reaches first defined it */
    MacroUsed,
};
using PrefixFactTold = void (*)(void *context, PrefixFact fact,
                                const char *path, uint32_t position);
} // namespace cplusplus
