/*
 * symbol-name.h: the symbols of sema2's entities, by the C++ ABI of the
 * target: the Itanium C++ ABI's (mangling.h) or Microsoft's
 * (microsoft-mangling.h).
 */
#pragma once

#include "mangling.h"
#include "microsoft-mangling.h"

#include <variant>

namespace cplusplus::sema2
{

/* a constructor's or destructor's symbols: what a complete object, a base
   class subobject and a delete-expression call */
enum class StructorSymbol : uint8_t { Complete, Base, Deleting };

class SymbolName
{
  public:
    /* the symbol is appended to `out` */
    SymbolName(Context &context, common::Buffer *out)
        : mangler(chosen(context, out))
    {
    }
    /* the entity's symbol; a constructor's or destructor's is Base */
    void symbol(Declaration entity);
    /* [stmt.dcl]/3: the symbol of a variable of static storage duration
       local to `function`, after `earlier` ones of its name there */
    void local_symbol(Function function, Declaration entity, uint32_t earlier);
    void structor_symbol(Function structor, StructorSymbol which);
    /* [class.default.ctor]/4, [class.dtor]/10: the implicitly-defined
       default constructor or destructor of `c` */
    void implicit_member_symbol(Class c, bool destructor, StructorSymbol which);
    /* [impl.clang], Microsoft's: a static local's guard */
    void static_guard(Variable local, uint32_t number);
    /* a type's name in its type_info */
    void type_name(Type of);
    /* the symbol written names an entity unique to the translation unit
       ([basic.link]): it is local to the object file */
    bool unit_local() const;

  private:
    using Chosen = std::variant<Mangler, MicrosoftMangler>;
    static Chosen chosen(Context &context, common::Buffer *out);
    Chosen mangler;
};

} // namespace cplusplus::sema2
