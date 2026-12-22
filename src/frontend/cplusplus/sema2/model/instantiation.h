/*
 * instantiation.h: an instantiated entity's lifecycle and the explicit
 * declarations made of it ([temp.inst], [temp.expl.spec], [temp.explicit]).
 */
#pragma once

#include <stdint.h>

namespace cplusplus::sema2
{

/* [temp.inst]: where a templated entity's instantiated definition is:
   not begun; used before its template's definition, so made at the end of
   the translation unit ([temp.point]/7); being made (a recursive use finds
   it, [temp.inst]/16); made; failed, reported once (a later use passes the
   failure up) */
enum class Instantiation : uint8_t {
    NotBegun,
    Awaited,
    Defining,
    Defined,
    Diagnosed,
    Unsupported
};

/* [temp.expl.spec], [temp.explicit]: what an explicit declaration made of
   a specialization or a member of one: nothing; an explicit
   specialization (its own definition, /1); the subject of an explicit
   instantiation declaration (defined in another unit, [temp.explicit]/10)
   or definition (defined here, used or not, /2) */
enum class Explicitly : uint8_t {
    No,
    Specialized,
    InstantiatedElsewhere,
    Instantiated
};

} // namespace cplusplus::sema2
