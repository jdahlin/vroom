#ifndef VCC_CPLUSPLUS_RAW_OBJECT_H
#define VCC_CPLUSPLUS_RAW_OBJECT_H

/*
 * [basic.start.static]/2: a constant-initialized object of a variable as its
 * bytes, as the target stores them (both targets are little-endian), and the
 * relocations against the symbols it names, from the analysis alone.  A constant integer, enumeration, bool, float or
 * double; a Zero value; an array of such; a null pointer or the address of an
 * object of static storage duration or a function; a plain class of such (no
 * virtual bases, no union with a base, a dynamic class's table pointer).
 * ConstantData builds it (constant-data.h); anything else is initialized when
 * the program runs.
 */

#include "frontend/cplusplus/owned.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* the symbol a relocation names; the caller makes it */
struct RawObjectTarget {
    enum class Kind : uint8_t {
        Address,    /* the variable or function entity, its address taken */
        Function,   /* the member function entity, used */
        VcallThunk, /* the Microsoft vcall thunk of the virtual function entity */
        VirtualTable,  /* the virtual table of the class entity */
        StringLiteral, /* the string literal node `literal` */
        Label, /* the address of the label of LabelAddress node `literal` */
        SourceLocation, /* the object of the source-location node `literal` */
        ExtendedTemporary, /* the temporary the reference variable `entity` extends */
        MemberTemporary, /* the temporary a reference member extends, bound by the node `literal` */
    };
    Kind kind = Kind::Address;
    EntityIndex entity;
    SemanticIndex literal;
    TokenIndex at;
};

struct RawObjectRelocation {
    uint32_t offset = 0;
    RawObjectTarget target;
    int64_t addend = 0;
    uint8_t size = 8;
};

struct RawObject {
    OwnedArray<uint8_t> bytes;
    OwnedArray<RawObjectRelocation> relocations;
    /* a large object that is all zero bits: no bytes, the symbol is .bss */
    bool zero = false;
};

} // namespace cplusplus

#endif
