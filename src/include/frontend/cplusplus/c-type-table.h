#ifndef VCC_CPLUSPLUS_C_TYPE_TABLE_H
#define VCC_CPLUSPLUS_C_TYPE_TABLE_H

/*
 * The C type table the back end reads (doc/PLAN-cxx-emit.md D4): every C++
 * type as a type of the C AST builder, a class as a C struct at the Itanium
 * layout's offsets, the parameter and member function types, and the names
 * and enumerations -g describes them with.  The lowering of bodies derives
 * from it; nothing here reads a body.
 */

#include "frontend/cplusplus/basic-type.h"
#include "frontend/cplusplus/c-front-end.h"
#include "frontend/cplusplus/class-struct-plan.h"
#include "frontend/cplusplus/lowering-failure.h"
#include "frontend/cplusplus/owned.h"
#include "frontend/cplusplus/parse.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"
#include "frontend/cplusplus/vtable-layout.h"

namespace cplusplus
{

/* the C qualifiers (cc::AST_QUALIFIER_*) of cv */
inline int c_qualifiers(Qualifiers cv)
{
    int q = 0;
    if (cv.has(cv_const))
        q |= cc::AstQualifierConst;
    if (cv.has(cv_volatile))
        q |= cc::AstQualifierVolatile;
    if (cv.has(cv_restrict))
        q |= cc::AstQualifierRestrict;
    return q;
}

class CTypeTable
{
  public:
    CTypeTable(SemanticAnalysis &analysis, TokenStream &tokens, cc::Context *c,
               int target)
        : analysis(analysis), tokens(tokens), c(c), target_id(target)
    {
    }
    CTypeTable(const CTypeTable &) = delete;
    CTypeTable &operator=(const CTypeTable &) = delete;

    LoweringFailure failure;

    /* the per-entity and per-type tables cover every entity and type: the
       analysis may add some while the unit is lowered (an instantiation
       the lowering asks for); new slots are unset */
    template <typename T, typename I>
    static void cover(OwnedArray<T, I> &a, size_t n)
    {
        size_t from = a.size();
        if (from >= n)
            return;
        a.resize_zeroed(n);
        /* (a type whose unset value is not all zero bytes) */
        const T unset{};
        const auto *bytes = static_cast<const unsigned char *>(
            static_cast<const void *>(&unset));
        for (size_t k = 0; k < sizeof(T); k++)
            if (bytes[k]) {
                for (size_t i = from; i < n; i++)
                    a[I{static_cast<uint32_t>(i)}] = unset;
                return;
            }
    }
    /* the tables of this class; a derived class covers its own too */
    virtual void cover_tables();

  protected:
    ~CTypeTable() = default;
    const SemanticAnalysis &analysis;
    TokenStream &tokens;
    cc::Context *c;
    int target_id;
    /* where everything is in the virtual tables and VTTs */
    VtableLayout vtable_layout{analysis};

    uint32_t fail(const char *what, TokenIndex at)
    {
        if (!*failure.what) {
            failure.what = what;
            failure.at = at;
        }
        return 0;
    }
    const struct Type &record(QualifiedType t) const
    {
        return analysis.type_table[t.unqualified()];
    }
    /* [ext:clang_vla]: the C expression of a variable length array's bound
       (0 and a failure when it has none); the lowering makes it, -g needs it
       even when no body is lowered */
    virtual uint32_t variable_bound(SemanticIndex bound) = 0;

    /* C types said once */
    cc::AstQualifiedType void_type =
        cc::ast_builder_type_basic(cc::AstTypeVoid);
    cc::AstQualifiedType pointer_to(cc::AstQualifiedType t)
    {
        return cc::ast_builder_type_pointer(c, t);
    }

    cc::AstQualifiedType type(QualifiedType t, TokenIndex at);
    cc::AstQualifiedType fundamental(FundamentalType f, TokenIndex at);
    /* the C type of a basic type (basic-type.h); refusal says why None is not built */
    cc::AstQualifiedType basic(BasicType b, TokenIndex at, const char *refusal);
    cc::AstQualifiedType class_type(EntityIndex e, TokenIndex at,
                                    bool data_only = false);
    /* [abi:pod]: a class without its tail padding, as a base whose tail
       padding the derived class reuses is held in it */
    cc::AstQualifiedType data_type(EntityIndex e, TokenIndex at);
    cc::AstQualifiedType class_tag(EntityIndex e);
    cc::AstQualifiedType pointee_type(QualifiedType t, TokenIndex at);
    cc::AstQualifiedType entity_type(EntityIndex e, TokenIndex at);
    /* a parameter's C type: a class passed by address is a pointer */
    cc::AstQualifiedType parameter_type(QualifiedType t, TokenIndex at);
    /* the C type of a member function of type function called on an
       object of type object: the object's address first ([class.this]) */
    cc::AstQualifiedType member_function_type(QualifiedType object,
                                              QualifiedType function,
                                              TokenIndex at);
    cc::AstQualifiedType member_function_pointer_type();
    cc::AstQualifiedType member_function_pair = 0;
    /* [impl.clang] a parameter or result whose convention is not implemented
       is refused */
    void refuse_dropped_trivial_abi(QualifiedType t, TokenIndex at);
    bool is_reference(QualifiedType t) const;
    bool without_linkage(QualifiedType t) const;
    /* an entity's identifier, appended to out */
    void spelling(EntityIndex e, OwnedBuffer &out);

    /* -g (debug-names.cpp) */
    void debug_scope(EntityIndex e, common::Buffer *out) const;
    void debug_virtual_bases(EntityIndex e, cc::AstQualifiedType made,
                             TokenIndex at);
    cc::AstQualifiedType debug_enum_type(sema::Enum enumeration, TokenIndex at);
    cc::AstQualifiedType debug_type(QualifiedType t, TokenIndex at);
    void debug_class_name(EntityIndex e, common::Buffer *out);
    void debug_type_name(QualifiedType t, common::Buffer *out);
    void debug_value_name(QualifiedType t, uint64_t value,
                          common::Buffer *out) const;
    /* -g: AST_DEBUG_REFERENCE or AST_DEBUG_RVALUE_REFERENCE */
    int reference_debug_kind(QualifiedType t) const;
    void gather_enumerators();

    /* the C struct of each class, 0 until made */
    OwnedArray<cc::AstQualifiedType, EntityIndex> records;
    OwnedArray<cc::AstQualifiedType, EntityIndex> data_records;
    /* [ext:clang_vla] the C type of each variable length array type (by
       the type's index), made once: its bound is lowered once, where the
       array is first named (its declaration) */
    OwnedArray<cc::AstQualifiedType, TypeIndex> variable_arrays;
    /* a data member or base subobject: its field's number in its class's
       C struct, which has padding fields where C's layout would place a
       member earlier than the ABI does; a class: its C struct's number of
       fields */
    OwnedArray<uint32_t, EntityIndex> c_fields;
    /* a base subobject whose field is the char array of its data size */
    OwnedArray<uint8_t, EntityIndex> tail_reused;
    /* a class named through a pointer or reference while another class's
       struct is being made: its tag exists, its fields wait until the
       outermost class is complete (else a member of it that is the class
       being made would be an incomplete struct); the classes waiting,
       with where each was named */
    OwnedArray<uint8_t, EntityIndex> deferred_class;
    OwnedArray<EntityIndex> deferred_classes;
    OwnedArray<TokenIndex> deferred_at;
    /* the nesting depth of the classes being made */
    uint32_t classes_in_progress = 0;
    OwnedArray<cc::AstQualifiedType, EntityIndex> debug_enums;
    OwnedArray<EntityIndex, EntityIndex> first_enumerator, next_enumerator;
    bool enumerators_gathered = false;
};

} // namespace cplusplus

#endif
