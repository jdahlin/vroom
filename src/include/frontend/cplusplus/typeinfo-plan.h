#ifndef VCC_CPLUSPLUS_TYPEINFO_PLAN_H
#define VCC_CPLUSPLUS_TYPEINFO_PLAN_H

/*
 * [abi:rtti], [abi:rtti-layout]: what the std::type_info object of a type is,
 * decided from the analysis alone: the run-time library's class that
 * describes the type, the entries of the object after its virtual table
 * pointer and name, and how the object and its name are linked.  Both
 * lowerings and later the direct emission of the objects use it
 * (doc/PLAN-cxx-emit.md U3).
 */

#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* __pointer_type_info's flags */
inline constexpr uint32_t pointer_const = 1, pointer_volatile = 2;
/* [abi:rtti-layout] __pointer_type_info's __incomplete_mask: the pointee is a
   class that is not complete (clang sets no __incomplete_class_mask) */
inline constexpr uint32_t pointer_incomplete = 8;

struct TypeinfoPlan {
    /* the library class (__class_type_info, ...) whose virtual table the
       object points into */
    const char *library = "__class_type_info";
    /* the number of pointer-sized entries of the object */
    uint32_t length = 2;
    /* Strong: external linkage, defined here; Internal: this unit's alone;
       Declared: another unit's (or the library's), not defined here; Weak:
       defined in every unit that uses it (a COMDAT group) */
    enum class Storage : uint8_t { Strong, Internal, Declared, Weak };
    Storage storage = Storage::Weak;
    bool define = true;
    /* entry index - 2 (the library table pointer and the name are the
       first two): a number, or the std::type_info object of a type */
    struct Entry {
        enum class Kind : uint8_t { Zero, Integer, Pointee };
        Kind kind = Kind::Zero;
        uint64_t integer = 0;
        TypeIndex type;
    };
    OwnedArray<Entry> entries;
    /* whether the object cannot be made, and why */
    bool refused = false;
    const char *refusal = "";
};

/* runtime: the library defines it; internal: the type has
   internal linkage; elsewhere: the class's tables are another unit's
   ([temp.explicit]/11) */
void plan_typeinfo(TypeIndex t, bool runtime, bool internal, bool elsewhere,
                   TypeinfoPlan &out);

} // namespace cplusplus

#endif
