#ifndef VCC_CPLUSPLUS_C_SYMBOL_TABLE_H
#define VCC_CPLUSPLUS_C_SYMBOL_TABLE_H

/*
 * The C symbols the back end reads, on top of the
 * C type table: the symbol of each function or variable, made at its first
 * use with its type, linkage, visibility, attributes and -g description, and
 * the tables that hold them.  What needs the lowering of a body (a type_info
 * object, a template parameter object's value, the structor types and the
 * throw bookkeeping) is asked through the virtual functions below.
 */

#include "frontend/cplusplus/c-type-table.h"
#include "frontend/cplusplus/constant-data.h"
#include "frontend/cplusplus/emission-worklist.h"
#include "frontend/cplusplus/symbol-visibility.h"

namespace cplusplus
{

class CSymbolTable : public CTypeTable
{
  public:
    CSymbolTable(SemanticAnalysis &semantics, TokenStream &token_stream,
                 cc::Context *unit, int target, bool inlines_hidden,
                 int default_visibility)
        : CTypeTable(semantics, token_stream, unit, target),
          constants(semantics, vtable_layout, PP_IS_X86_64(target),
                    token_stream.files.behavior.microsoft_abi,
                    token_stream.files.behavior.edition <
                        StandardEdition::Cplusplus11),
          visibility(semantics, inlines_hidden, default_visibility)
    {
    }
    void cover_tables() override;

  protected:
    ~CSymbolTable() = default;

    /* which variables are constant data, and its bytes */
    ConstantData constants;
    /* -fvisibility-inlines-hidden, -fvisibility= */
    VisibilityRules visibility;
    /* the unit's emission order: which functions a use made symbols of
       (symbol(), not declaring), the functions that wait for one and the
       structor variants made once called */
    EmissionWorklist worklist;
    struct DroppedFunction {
        EntityIndex entity;
        LoweringFailure failure;
    };
    OwnedArray<DroppedFunction> dropped_functions;
    /* declaring every function's symbol, which uses none */
    bool declaring_symbols = false;
    /* its symbol, for -g's static locals (0: none being lowered) */
    uint32_t defining_symbol = 0;

    /* the C symbol of each entity, 0 until made */
    OwnedArray<uint32_t, EntityIndex> symbols;
    /* the complete object constructor or destructor's symbol (C1, D1) of
       each special member function, 0 until made; symbols has the base
       object one (C2, D2) */
    OwnedArray<uint32_t, EntityIndex> complete_symbols;
    /* each virtual destructor's deleting destructor (D0), 0 until made */
    OwnedArray<uint32_t, EntityIndex> deleting_symbols;
    /* [abi:vtable]: each dynamic class's virtual table symbol, 0 until
       made; and class k's VTT symbol, defined with its construction virtual
       tables where k's virtual table is */
    OwnedArray<uint32_t, EntityIndex> vtables;
    OwnedArray<uint32_t, EntityIndex> vtts;

    /* what only the lowering of bodies knows */
    /* [abi:rtti]: type t's std::type_info object (a symbol, 0 and a failure
       where there is none) */
    virtual uint32_t typeinfo(TypeIndex t, TokenIndex at) = 0;
    /* [temp.param]/8: the C expression of a template parameter object's
       value (0: not lowered) */
    virtual bool parameter_object_data(uint32_t s, EntityIndex e) = 0;
    virtual cc::AstQualifiedType structor_type(EntityIndex e,
                                               TokenIndex at) = 0;
    virtual bool with_virtual_bases(EntityIndex e) const = 0;
    /* a call in the body being lowered whose callee may throw */
    virtual void note_call_may_throw(Optional<sema::Function> callee,
                                     QualifiedType function_type) = 0;

    uint32_t symbol(sema::Declared e, TokenIndex at, int variant = 2);
    cc::AstQualifiedType writable_type(QualifiedType t, TokenIndex at);
    bool typeinfo_in_runtime(TypeIndex t) const;
    void symbol_linkage(sema::Declared e, int &storage, uint32_t &flags) const;
    void gnu_attributes(sema::Declared e, uint32_t s);
    /* one of the functions named so far is always_inline */
    bool names_always_inline = false;
    void qualified_entity_name(EntityIndex e, common::Buffer *out) const;
    void describe_entity(sema::Declared e, const char *lead,
                         const OwnedBuffer &why);
    uint32_t parameter_object_symbol(sema::Declared e, const OwnedBuffer &name,
                                     cc::AstQualifiedType t, TokenIndex at);
    /* entity e's symbol s: its visibility attribute, the class's and
       namespace's around it, -fvisibility-inlines-hidden, its template
       arguments' (and its classes'); s's visibility when one decides */
    void symbol_visibility(sema::Declared e, uint32_t s);
    /* class k's virtual table, VTT or type_info object s: the class's */
    void class_symbol_visibility(TypeIndex t, uint32_t s);
    void apply_visibility(Optional<SymbolVisibility> v, uint32_t s);
};

} // namespace cplusplus

#endif
