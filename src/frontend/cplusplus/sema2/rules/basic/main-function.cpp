/*
 * main-function.cpp: [basic.start.main] main function.
 */
#include "main-function.h"

namespace cplusplus::sema2
{

/* [basic.start.main]/1: "A program shall contain a global function called
   main"; /3: "A program that declares a variable main at global scope ...
   is ill-formed": a main in a namespace is neither */
bool MainFunction::names(SyntaxElement declarator_id)
{
    return context.scope().is_global() && context.spells(declarator_id, "main");
}

Checked MainFunction::check_return_type(Location at, Type return_type)
{
    /* (int itself: const int is another type, which clang rejects too) */
    if (return_type.is_int() && !return_type.qualifiers().any())
        return done;
    return context.ill_formed(at, "basic.start.main",
                              "'main' must return 'int'");
}

} // namespace cplusplus::sema2
