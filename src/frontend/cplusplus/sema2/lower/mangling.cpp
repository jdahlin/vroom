/*
 * mangling.cpp: [abi:mangling] the symbols of sema2's entities.
 */
#include "mangling.h"

#include <string.h>

namespace cplusplus::sema2
{

/*
 * [abi:mangling-structure]: the section exempts the names of entities with
 * C language linkage and of variables of the global namespace: their
 * symbol is the identifier.  main is not mangled either: its symbol is the
 * one the C run time calls ([basic.start.main]/1; every Itanium
 * implementation spells it main).
 */
bool Mangler::is_exempt(Declaration entity) const
{
    if (auto function = entity.as_function())
        return function->is_main();
    return entity.scope().is_global();
}

void Mangler::symbol(Declaration entity)
{
    if (is_exempt(entity)) {
        size_t length = 0;
        const char *identifier = context.spelling(entity.name(), &length);
        common::buffer_append(out, identifier, length);
        return;
    }
    mangled_name(entity);
}

/*
 * [abi:mangling-structure]:
 *
 *     <mangled-name> ::= _Z <encoding>
 */
void Mangler::mangled_name(Declaration entity)
{
    writer.write(itanium::Terminal::UnderscoreZMangledName);
    encoding(entity);
}

/*
 * [abi:mangling-structure]:
 *
 *     <encoding> ::= <function name> <bare-function-type>
 *                ::= <data name>
 *                ::= <special-name>
 */
void Mangler::encoding(Declaration entity)
{
    name(entity);
    if (auto function = entity.as_function())
        bare_function_type(*function);
}

/*
 * [abi:mangle.name]:
 *
 *     <name> ::= <nested-name>
 *            ::= <unscoped-name>
 *            ::= <unscoped-template-name> <template-args>
 *            ::= <local-name>
 *
 * no template, no local entity yet: a member of the global namespace or of
 * ::std is an <unscoped-name>, of another namespace a <nested-name>
 */
void Mangler::name(Declaration entity)
{
    Scope region = entity.scope();
    if (region.is_global() || is_std(region))
        unscoped_name(entity);
    else
        nested_name(entity);
}

/*
 * [abi:mangle.name]:
 *
 *     <unscoped-name> ::= <unqualified-name>
 *                     ::= St <unqualified-name>   # ::std::
 */
void Mangler::unscoped_name(Declaration entity)
{
    if (is_std(entity.scope()))
        writer.write(itanium::Terminal::StStdPrefix);
    unqualified_name(entity);
}

/*
 * [abi:mangle.name]:
 *
 *     <nested-name> ::= N [<CV-qualifiers>] [<ref-qualifier>] <prefix> <unqualified-name> E
 *
 * no qualifiers: those are a member function's
 */
void Mangler::nested_name(Declaration entity)
{
    writer.write(itanium::Terminal::NNestedName);
    prefix(*entity.scope().owner());
    unqualified_name(entity);
    writer.write(itanium::Terminal::EEnd);
}

/*
 * [abi:mangle.name]:
 *
 *     <prefix> ::= <unqualified-name>
 *              ::= <prefix> <unqualified-name>
 *              ::= <substitution>
 *
 * the namespaces around the entity, outermost first; ::std is the
 * <substitution> St ([abi:mangling-compression]).  An inline namespace is
 * written as any other.  (Each prefix is a substitution candidate, but
 * nothing in a name of no parameters and no template arguments can repeat
 * one: compression comes with parameter types.)
 */
void Mangler::prefix(Declaration enclosing)
{
    Scope region = enclosing.scope();
    if (is_std(enclosing)) {
        writer.write(itanium::Terminal::StStdPrefix);
        return;
    }
    if (!region.is_global())
        prefix(*region.owner());
    unqualified_name(enclosing);
}

/* [abi:mangling-compression]: "<substitution> ::= St # ::std::" */
bool Mangler::is_std(Scope region) const
{
    auto owner = region.owner();
    return owner && is_std(*owner);
}

bool Mangler::is_std(Declaration entity) const
{
    if (!entity.as_namespace() || !entity.scope().is_global())
        return false;
    size_t length = 0;
    const char *spelled = context.spelling(entity.name(), &length);
    return length == 3 && !memcmp(spelled, "std", 3);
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
