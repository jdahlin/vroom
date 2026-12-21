/*
 * mangling.h: [abi:mangling] the symbols of sema2's entities, one method per
 * production of the grammar, written with the shared Itanium writer
 * (frontend/itanium/writer.h).
 */
#pragma once

#include "../context/context.h"
#include "common/buffer.h"
#include "frontend/itanium/writer.h"

namespace cplusplus::sema2
{

class Mangler
{
  public:
    Mangler(const Context &context, common::Buffer *out)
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
       default constructor or destructor of `c`, its base object one:
       _ZN <prefix> C2 E v, _ZN <prefix> D2 E v */
    void implicit_member_symbol(Class c, bool destructor);

  private:
    /* [abi:mangling-structure] */
    bool is_exempt(Declaration entity) const;
    void mangled_name(Declaration entity);
    void encoding(Declaration entity);
    /* [abi:mangle.name] */
    void name(Declaration entity);
    void unscoped_name(Declaration entity);
    void nested_name(Declaration entity);
    void prefix(Declaration enclosing);
    void unqualified_name(Declaration entity);
    /* [abi:mangling-operator] */
    itanium::OperatorName operator_name(Function f);
    void source_name(Name identifier);
    bool complete_constructor = false;
    /* [abi:mangle.function-type] */
    void bare_function_type(Function function);
    /* [abi:mangling-type] */
    void type(Type written);
    void compound_type(Type written);
    /* [abi:mangle.function-type]: F <return type> <bare-function-type> E */
    void function_type(FunctionType function);
    /* [abi:mangling-compression]: a type written before, as its
       <substitution>; false when it is not a candidate yet */
    bool substitution(Type written);
    /* [abi:mangling-compression]: an entity written before, as its
       <substitution>; false when it is not a candidate yet */
    bool substitution(Declaration entity);
    /* [abi:mangling-compression]: the region is ::std's, written St */
    bool is_std(Scope region) const;
    bool is_std(Declaration entity) const;

    const Context &context;
    common::Buffer *out;
    itanium::Writer writer;
    /* [abi:mangling-compression]: the substitution candidates, in the order
       they were written: the prefixes and class types, as declarations,
       and the other types but the builtin ones */
    struct Candidate {
        bool is_type = false;
        DeclarationIndex declaration;
        StoredType type;
    };
    OwnedArray<Candidate> candidates;
};

} // namespace cplusplus::sema2
