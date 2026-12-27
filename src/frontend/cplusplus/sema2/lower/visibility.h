/*
 * visibility.h: [impl.clang] the ELF visibility of the symbols of an entity
 * and of a class ([ext:gnu_attributes] visibility and type_visibility,
 * -fvisibility=, -fvisibility-inlines-hidden): its own attribute decides,
 * else its class's or namespace's, narrowed by its template arguments'
 * types.
 */
#pragma once

#include "../context/context.h"
#include "../model/class.h"
#include "../model/function.h"

namespace cplusplus::sema2
{

class SymbolVisibilities
{
  public:
    /* `otherwise`: -fvisibility='s; `inlines_hidden`:
       -fvisibility-inlines-hidden */
    SymbolVisibilities(const Context &context, SymbolVisibility otherwise,
                       bool inlines_hidden)
        : context(context), otherwise(otherwise), inlines_hidden(inlines_hidden)
    {
    }
    /* no symbol of the unit is anything but default */
    bool all_default() const
    {
        return otherwise == SymbolVisibility::Default && !inlines_hidden &&
               !context.asks_visibility();
    }
    /* of a function's or variable's symbol whose declarations ask `asked`
       (Unsaid: -fvisibility='s of a definition, default of another unit's) */
    SymbolVisibility of_entity(Declaration entity,
                               const SymbolAttributes &asked) const;
    /* of an implicit constructor or destructor of `c` */
    SymbolVisibility of_implicit_member(Class c) const;
    /* of a type's type_info object, and a class's virtual tables */
    SymbolVisibility of_type(Type type) const;

  private:
    SymbolVisibility attributed(Optional<Declaration> around,
                                bool classes) const;
    /* a visibility, and whether an attribute says it (-fvisibility=
       otherwise) */
    struct Found {
        SymbolVisibility visibility = SymbolVisibility::Default;
        bool by_attribute = false;
    };
    static Found more_restrictive_found(Found a, Found b);
    Found type_visibility(Type type, uint32_t depth) const;
    Found arguments_visibility(Declaration entity, uint32_t depth) const;
    Found narrowed(Found found, Declaration entity, uint32_t depth) const;

    const Context &context;
    SymbolVisibility otherwise;
    bool inlines_hidden;
};

} // namespace cplusplus::sema2
