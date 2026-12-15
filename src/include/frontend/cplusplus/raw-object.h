#ifndef VCC_CPLUSPLUS_RAW_OBJECT_H
#define VCC_CPLUSPLUS_RAW_OBJECT_H

/*
 * [basic.start.static]/2: a constant-initialized object of a variable as its
 * bytes, as the target stores them (both targets are little-endian), and the
 * relocations against the symbols it names, from the analysis alone
 * (doc/PLAN-cxx-emit.md U3).  A constant integer, enumeration, bool, float or
 * double; a Zero value; an array of such; a null pointer or the address of an
 * object of static storage duration or a function; a plain class of such (no
 * virtual bases, no union with a base, a dynamic class's table pointer).
 * Anything else is false and the caller keeps the initializer.
 */

#include "frontend/cplusplus/owned.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/constant-data.h"
#include "frontend/cplusplus/vtable-layout.h"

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

class RawObjectBuilder
{
  public:
    RawObjectBuilder(const SemanticAnalysis &analysis,
                     const codegen::ConstantData &constants,
                     const VtableLayout &vtable_layout, int adj_shift,
                     SemanticAnalysis &evaluator, bool x87_long_double,
                     bool microsoft = false)
        : analysis(analysis), evaluator(evaluator), constants(constants),
          vtable_layout(vtable_layout), adj_shift(adj_shift),
          x87_long_double(x87_long_double), microsoft(microsoft)
    {
    }
    /* the whole object of type `object` initialized by `definition`, or
       false.  A const scalar's reads are folded from its initializer by the
       C walker, which needs the body; folds_reads: nothing reads it from a
       body (the direct builder folds from the tree), so it is bytes too */
    bool build(QualifiedType object, SemanticIndex definition, bool folds_reads,
               RawObject &out) const;
    /* the zero-initialized object of that type: zero bits, but -1 at each
       pointer to data member */
    bool null_object(QualifiedType object, RawObject &out) const;

  private:
    const SemanticAnalysis &analysis;
    /* the same analysis, to evaluate an expression (it is not const) */
    SemanticAnalysis &evaluator;
    const codegen::ConstantData &constants;
    const VtableLayout &vtable_layout;
    /* how many bits of a member function pointer's adj the virtual flag takes (x86-64 0, else 1) */
    int adj_shift;
    /* long double is x87 extended (x86-64), else binary128 or a double */
    bool x87_long_double;
    bool microsoft;
    /* build()'s folds_reads: a const member or element is bytes as well */
    mutable bool reads_folded = false;
    const SemanticNode &node(SemanticIndex n) const
    {
        return analysis.semantics[n];
    }
    const Type &record(QualifiedType t) const
    {
        return analysis.type_table[t.unqualified()];
    }
    bool bytes_of(SemanticIndex index, QualifiedType object, uint64_t base,
                  EntityIndex complete, uint64_t at, OwnedArray<uint8_t> &bytes,
                  OwnedArray<RawObjectRelocation> &relocations) const;
    bool
    member_pointer_bytes(SemanticIndex index, QualifiedType object,
                         uint64_t base, OwnedArray<uint8_t> &bytes,
                         OwnedArray<RawObjectRelocation> &relocations) const;
    bool peel_address(SemanticIndex index, SemanticIndex &place,
                      int64_t &pointer_addend, bool &integer,
                      uint64_t &bits) const;
    bool address_bytes(SemanticIndex index, uint64_t base,
                       OwnedArray<uint8_t> &bytes,
                       OwnedArray<RawObjectRelocation> &relocations) const;
    bool evaluated_pointer(SemanticIndex index, uint64_t base,
                           OwnedArray<uint8_t> &bytes,
                           OwnedArray<RawObjectRelocation> &relocations) const;
    bool null_member_pointers(QualifiedType t, uint64_t base,
                              OwnedArray<uint8_t> &bytes) const;
    bool place_relocation(SemanticIndex place, int64_t addend, uint64_t base,
                          TokenIndex at,
                          OwnedArray<RawObjectRelocation> &relocations) const;
    bool reference_to_object(SemanticIndex definition, RawObject &out) const;
    bool bit_field(SemanticIndex index, const Entity &m, uint64_t base,
                   OwnedArray<uint8_t> &bytes) const;
};

} // namespace cplusplus

#endif
