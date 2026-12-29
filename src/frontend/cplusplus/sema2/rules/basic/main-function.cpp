/*
 * main-function.cpp: [basic.start.main] main function.
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :rules_basic;

extern "C++" {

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

void MainFunction::used(Location at)
{
    context.pedantic_extension(at, "main",
                               "referring to 'main' within an expression is a "
                               "Clang extension");
}

/* char **, whatever its cv-qualifiers ([impl.clang]) */
static bool pointer_to_strings(Type type)
{
    auto pointer = type.as_pointer();
    if (!pointer)
        return false;
    auto string = pointer->pointee().as_pointer();
    return string && string->pointee().unqualified() ==
                         Type::fundamental(FundamentalType::Char);
}

Checked MainFunction::check_parameters(Location at, ParameterList parameters)
{
    uint32_t given = parameters.size();
    if (parameters.variadic())
        context.extension_warning(
            at, "main", "'main' is not allowed to be declared variadic");
    if (given > 3)
        return context.ill_formed(at, "basic.start.main",
                                  "too many parameters ({}) for 'main': must "
                                  "be 0, 2, or 3",
                                  common::Int128{given});
    if (given == 1)
        context.warning(at, "main", "only one parameter on 'main' declaration");
    /* (each parameter's type is its own) */
    Failures failed;
    uint32_t i = 0;
    for (Parameter parameter : parameters) {
        Type type = parameter.type.unqualified();
        if (i == 0 && !type.is_int())
            failed.add(context.ill_formed(
                at, "basic.start.main",
                "first parameter of 'main' (argument count) must be of type "
                "'int'"));
        if (i == 1 && !pointer_to_strings(type))
            failed.add(context.ill_formed(
                at, "basic.start.main",
                "second parameter of 'main' (argument array) must be of type "
                "'char **'"));
        if (i == 2 && !pointer_to_strings(type))
            failed.add(context.ill_formed(
                at, "basic.start.main",
                "third parameter of 'main' (environment) must be of type "
                "'char **'"));
        i++;
    }
    if (failed)
        return failed.failed();
    return done;
}

} // namespace cplusplus::sema2

} // extern "C++"
