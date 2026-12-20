/*
 * main-function.cpp: [basic.start.main] main function.
 */
#include "main-function.h"

namespace cplusplus::sema2
{

bool MainFunction::names(TokenIndex declarator_id)
{
    return context.spells(declarator_id, "main");
}

bool MainFunction::check_return_type(TokenIndex declarator_id, Type return_type)
{
    if (return_type.is_int())
        return true;
    context.ill_formed(declarator_id, "basic.start.main",
                       "'main' must return 'int'");
    return false;
}

} // namespace cplusplus::sema2
