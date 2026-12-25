/*
 * symbol-name.cpp: see symbol-name.h.
 */
#include "symbol-name.h"

namespace cplusplus::sema2
{

SymbolName::Chosen SymbolName::chosen(Context &context, common::Buffer *out)
{
    if (context.microsoft_layout())
        return Chosen(std::in_place_type<MicrosoftMangler>, context, out);
    return Chosen(std::in_place_type<Mangler>, context, out);
}

/* the function of a destructor of a class (Microsoft's constructors have
   one symbol) */
static MicrosoftStructor microsoft_structor(Class of, StructorSymbol which)
{
    if (which == StructorSymbol::Deleting)
        return MicrosoftStructor::VectorDeleting;
    if (which == StructorSymbol::Complete && of.has_virtual_bases())
        return MicrosoftStructor::Complete;
    return MicrosoftStructor::Base;
}

void SymbolName::symbol(Declaration entity)
{
    if (auto *microsoft = std::get_if<MicrosoftMangler>(&mangler))
        microsoft->symbol(entity);
    else
        std::get_if<Mangler>(&mangler)->symbol(entity);
}

void SymbolName::local_symbol(Function function, Declaration entity,
                              uint32_t earlier)
{
    if (auto *microsoft = std::get_if<MicrosoftMangler>(&mangler))
        microsoft->symbol(entity);
    else
        std::get_if<Mangler>(&mangler)->local_symbol(function, entity, earlier);
}

void SymbolName::structor_symbol(Function structor, StructorSymbol which)
{
    if (auto *microsoft = std::get_if<MicrosoftMangler>(&mangler)) {
        microsoft->structor_symbol(
            structor, microsoft_structor(*structor.object_class(), which));
        return;
    }
    Mangler &itanium = *std::get_if<Mangler>(&mangler);
    switch (which) {
    case StructorSymbol::Complete:
        itanium.complete_constructor_symbol(structor);
        return;
    case StructorSymbol::Base:
        itanium.symbol(structor);
        return;
    case StructorSymbol::Deleting:
        itanium.deleting_destructor_symbol(structor);
        return;
    }
}

void SymbolName::implicit_member_symbol(Class c, bool destructor,
                                        StructorSymbol which)
{
    if (auto *microsoft = std::get_if<MicrosoftMangler>(&mangler)) {
        microsoft->implicit_member_symbol(c, destructor,
                                          microsoft_structor(c, which));
        return;
    }
    using enum itanium::Terminal;
    itanium::Terminal variant = C2BaseConstructor;
    if (which == StructorSymbol::Deleting)
        variant = D0DeletingDestructor;
    else if (destructor && which == StructorSymbol::Complete)
        variant = D1CompleteDestructor;
    else if (destructor)
        variant = D2BaseDestructor;
    else if (which == StructorSymbol::Complete)
        variant = C1CompleteConstructor;
    std::get_if<Mangler>(&mangler)->implicit_member_symbol(c, variant);
}

void SymbolName::static_guard(Variable local, uint32_t number)
{
    std::get_if<MicrosoftMangler>(&mangler)->static_guard(local, number);
}

void SymbolName::type_name(Type of)
{
    if (auto *microsoft = std::get_if<MicrosoftMangler>(&mangler))
        microsoft->type_name(of);
    else
        std::get_if<Mangler>(&mangler)->type_name(of);
}

bool SymbolName::unit_local() const
{
    if (const auto *microsoft = std::get_if<MicrosoftMangler>(&mangler))
        return microsoft->unit_local();
    return std::get_if<Mangler>(&mangler)->unit_local();
}

} // namespace cplusplus::sema2
