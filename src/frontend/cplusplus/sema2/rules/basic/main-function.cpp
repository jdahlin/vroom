/*
 * main-function.cpp: [basic.start.main] main function.
 */
#include "main-function.h"

namespace cplusplus::sema2
{

bool MainFunction::names(SyntaxElement declarator_id)
{
    return context.spells(declarator_id, "main");
}

bool MainFunction::check_return_type(Location at, Type return_type)
{
    if (return_type.is_int())
        return true;
    context.ill_formed(at, "basic.start.main", "'main' must return 'int'");
    return false;
}

} // namespace cplusplus::sema2
