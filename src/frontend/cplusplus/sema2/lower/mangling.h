/*
 * mangling.h: [abi:mangling] the symbols of sema2's entities, one method per
 * production of the grammar, written with the shared Itanium writer
 * (frontend/itanium/writer.h).
 */
#pragma once

#include "vtable-layout.h"
#include "../context/context.h"
#include "../model/closure.h"
#include "common/buffer.h"
#include "frontend/itanium/writer.h"

namespace cplusplus::sema2
{

class Mangler
{
  public:
    Mangler(Context &context, common::Buffer *out)
        : context(context), out(out), writer(out)
    {
    }
    /* the entity's symbol: its <mangled-name>, or the identifier where the
       ABI exempts it */
    void symbol(Declaration entity);
    /* [abi:mangling-scope]: the symbol of a variable of static storage
       duration local to function, after earlier ones of its name there */
    void local_symbol(Function function, Declaration entity, uint32_t earlier);
    /* [abi:mangling-special-ctor-dtor]: a constructor's complete object
       constructor (C1) symbol, a destructor's complete object destructor
       (D1); symbol() gives the base object one's (C2, D2) */
    void complete_constructor_symbol(Function constructor)
    {
        complete_constructor = true;
        symbol(constructor);
    }
    /* [class.default.ctor]/4, [class.dtor]/10: the implicitly-defined
       default constructor or destructor of `c`, _ZN <prefix> C2 E v or
       _ZN <prefix> D2 E v by its `variant` (C1, C2, D0, D1, D2) */
    void implicit_member_symbol(Class c, itanium::Terminal variant);
    /* [abi:mangling-scope]: the symbol names an entity local to a function,
       whose encoding is not written yet */
    bool names_local_entity() const
    {
        return local_entity;
    }
    /* [abi:mangling-special-ctor-dtor]: a virtual destructor's deleting
       destructor (D0) symbol */
    void deleting_destructor_symbol(Function destructor)
    {
        deleting_destructor = true;
        symbol(destructor);
    }
    /* [abi:mangling-special-thunks]: the symbol of the thunk `thunk` of
       `function`, or (`of` alone) of the implicit destructor of `of`; a
       destructor's `variant` D1 or D0 */
    void thunk_symbol(Optional<Function> function, Class of,
                      itanium::Terminal variant, const Thunk &thunk);
    /* [impl.clang]: the construction virtual table of the base class
       subobject of class `base` at `offset` in `c`: _Z TC <type> <offset>
       _ <base type> */
    void construction_vtable_symbol(Class c, uint64_t offset, Class base);
    /* [abi:mangling-special-vtables]: _Z TV <type>, _Z TI <type>, _Z TS
       <type> of class `c` (`which` TV, TI or TS) */
    void special_symbol(itanium::Terminal which, Class c)
    {
        special_symbol(which, Type::of_class(c));
    }
    /* the <type> of class `c` alone: a type_info's name ([abi:rtti-layout]) */
    void type_name(Class c)
    {
        type_name(Type::of_class(c));
    }
    /* ... of any type */
    void special_symbol(itanium::Terminal which, Type of);
    void type_name(Type of);

    /* the symbol written names an entity unique to the translation unit
       ([basic.link]): it is local to the object file */
    bool unit_local() const
    {
        return names_unit_local;
    }

  private:
    bool names_unit_local = false;
    /* [abi:mangling-scope]: the closure type around `entity`, or itself,
       written in a function (the innermost; none: `entity` is of no
       function's scope) */
    static Optional<Closure> local_closure(Declaration entity);
    void local_name(Closure closure, Declaration entity,
                    Optional<Specialization> dependent);
    void function_scope(Function function);
    /* [abi:closure-types] */
    void closure_type_name(Closure closure);
    /* [abi:mangling-special-thunks]: h <offset> _, or v <offset> _
       <virtual offset> _ */
    void call_offset(int64_t constant, int64_t entry);
    void implicit_member_encoding(Class c, itanium::Terminal variant);
    /* [abi:mangling-structure] */
    bool is_exempt(Declaration entity) const;
    void mangled_name(Declaration entity);
    void encoding(Declaration entity);
    void specialization_encoding(Specialization specialization, Function made);
    /* (`constrained`: a function template's, its parameters'
       type-constraints and its requires-clause written too; `from`: the
       arguments before it left out) */
    void template_args(Specialization specialization,
                       Optional<Template> constrained = none_value,
                       uint32_t from = 0);
    /* [impl.clang]: a type-constraint's concept: Tk <name> [<template-args>] */
    void type_constraint(Expression constraint);
    void qualifier_levels(Scope region, uint8_t levels);
    void expr_primary(Type of, uint64_t value);
    void expression(Expression e);
    /* [impl.clang]: clang's enable_if */
    void enable_if_qualifier(Function f);
    static bool is_condition_primary(Expression e);
    void condition(Expression converted);
    void sizeof_value(Expression e, Type type);
    void parameter(Variable of);
    /* [abi:mangle.name] */
    /* (`dependent`: the template's dependent simple-template-id, of a
       function template's signature) */
    void name(Declaration entity,
              Optional<Specialization> dependent = none_value);
    void unscoped_name(Declaration entity, Optional<Specialization> dependent);
    void nested_name(Declaration entity, Optional<Specialization> dependent);
    void prefix(Declaration enclosing);
    void unqualified_name(Declaration entity);
    void unnamed_type_name(Declaration entity);
    void entity_name(Declaration entity,
                     Optional<Specialization> dependent = none_value);
    /* [abi:mangling-operator] */
    Type converted_type(Function f);
    itanium::OperatorName operator_name(Function f);
    void source_name(Name identifier);
    /* a DependentName's qualifier as a <prefix>: a template parameter, a
       dependent template-id, or another DependentName's parts */
    void nested_prefix(Type qualifier);
    bool local_entity = false;
    bool complete_constructor = false;
    bool deleting_destructor = false;
    /* [abi:mangle.function-type] */
    void bare_function_type(Function function);
    /* [abi:mangling-type] */
    void type(Type written);
    void compound_type(Type written);
    /* [abi:mangle.function-type]: F <return type> <bare-function-type> E */
    void function_type(FunctionType function);
    void cv_qualifiers(CvQualifiers cv);
    void ref_qualifier(RefQualifier ref);
    /* [abi:mangling-compression]: a type written before, as its
       <substitution>; false when it is not a candidate yet */
    bool substitution(Type written);
    /* whether two types of dependent expressions are one, written apart */
    bool same_encoding(Type a, Type b);
    /* [abi:mangling-compression]: an entity written before, as its
       <substitution>; false when it is not a candidate yet */
    bool substitution(Declaration entity);
    /* [abi:mangling-compression]: the region is ::std's, written St */
    bool is_std(Scope region) const;
    bool is_std(Declaration entity) const;

    Context &context;
    common::Buffer *out;
    itanium::Writer writer;
    /* [abi:mangling-compression]: the substitution candidates, in the order
       they were written: the prefixes and class types, as declarations,
       and the other types but the builtin ones */
    struct Candidate {
        bool is_type = false;
        /* (none: a component that is no candidate for another) */
        Optional<DeclarationIndex> declaration;
        StoredType type;
    };
    OwnedArray<Candidate> candidates;
    /* same_encoding's: no <substitution> is written */
    bool in_full = false;
    /* the function whose enable_if is written */
    Optional<Function> condition_of;
};

} // namespace cplusplus::sema2
