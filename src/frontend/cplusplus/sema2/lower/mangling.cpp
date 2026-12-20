/*
 * mangling.cpp: [abi:mangling] the symbols of sema2's entities.
 */
#include "mangling.h"

namespace cplusplus::sema2
{

/*
 * [abi:mangling-structure]: the section exempts the names of entities with
 * C language linkage and of variables of the global namespace: their
 * symbol is the identifier.  main is not mangled either: its symbol is the
 * one the C run time calls ([basic.start.main]/1; every Itanium
 * implementation spells it main).  (Every variable is of the global
 * namespace so far.)
 */
bool Mangler::is_exempt(Declaration entity)
{
    auto function = entity.as_function();
    return !function || function->is_main();
}

void Mangler::symbol(Declaration entity)
{
    if (is_exempt(entity)) {
        size_t length = 0;
        const char *identifier = context.spelling(entity.name(), &length);
        common::buffer_append(out, identifier, length);
        return;
    }
    mangled_name(*entity.as_function());
}

/*
 * [abi:mangling-structure]:
 *
 *     <mangled-name> ::= _Z <encoding>
 */
void Mangler::mangled_name(Function function)
{
    writer.write(itanium::Terminal::UnderscoreZMangledName);
    encoding(function);
}

/*
 * [abi:mangling-structure]:
 *
 *     <encoding> ::= <function name> <bare-function-type>
 *                ::= <data name>
 *                ::= <special-name>
 *
 * the first for a function
 */
void Mangler::encoding(Function function)
{
    name(function);
    bare_function_type(function);
}

/*
 * [abi:mangle.name]:
 *
 *     <name> ::= <nested-name>
 *            ::= <unscoped-name>
 *            ::= <unscoped-template-name> <template-args>
 *            ::= <local-name>
 *
 * an entity of the global namespace, no template: <unscoped-name>
 */
void Mangler::name(Declaration entity)
{
    unscoped_name(entity);
}

/*
 * [abi:mangle.name]:
 *
 *     <unscoped-name> ::= <unqualified-name>
 *                     ::= St <unqualified-name>   # ::std::
 */
void Mangler::unscoped_name(Declaration entity)
{
    unqualified_name(entity);
}

/*
 * [abi:mangle.name]:
 *
 *     <unqualified-name> ::= <operator-name> [<abi-tags>]
 *                        ::= <ctor-dtor-name>
 *                        ::= <source-name>
 *                        ::= <unnamed-type-name>
 *                        ::= DC <source-name>+ E
 *
 * a name that is an identifier: <source-name>
 */
void Mangler::unqualified_name(Declaration entity)
{
    source_name(entity.name());
}

/*
 * [abi:mangle.name]:
 *
 *     <source-name> ::= <positive length number> <identifier>
 */
void Mangler::source_name(Name identifier)
{
    size_t length = 0;
    const char *spelled = context.spelling(identifier, &length);
    writer.source_name(spelled, length);
}

/*
 * [abi:mangle.function-type]:
 *
 *     <bare-function-type> ::= <signature type>+
 *
 * "the types of the function's parameters ... When the function takes no
 * parameters, ... a single v is used."  The return type is not encoded for
 * a function that is no template.
 */
void Mangler::bare_function_type(Function function)
{
    (void)function; /* (no parameters yet) */
    writer.write(itanium::Builtin::Void);
}

} // namespace cplusplus::sema2
