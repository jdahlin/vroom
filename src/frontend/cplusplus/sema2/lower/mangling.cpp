/*
 * mangling.cpp: [abi:mangling] the symbols of sema2's entities.
 */
#include "mangling.h"

#include "common/fail.h"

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
    return entity.scope().is_global() && !entity.has_internal_linkage();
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
 * [abi:mangling-scope]:
 *
 *     <local-name> ::= Z <function encoding> E <entity name> [<discriminator>]
 *     <discriminator> ::= _ <non-negative number>
 *
 * "the first occurrence of an entity name is not given a discriminator,
 * the second _0, the third _1"; the name is a <mangled-name>'s <encoding>
 * (a <data name>)
 */
void Mangler::local_symbol(Function function, Declaration entity,
                           uint32_t earlier)
{
    writer.write(itanium::Terminal::UnderscoreZMangledName);
    writer.write(itanium::Terminal::ZLocalName);
    encoding(function);
    writer.write(itanium::Terminal::EEnd);
    source_name(entity.name());
    if (earlier)
        writer.discriminator(earlier - 1);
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
 * the namespaces and classes around the entity, outermost first; ::std is
 * the <substitution> St ([abi:mangling-compression]).  An inline namespace
 * is written as any other.  Each prefix is a substitution candidate: one
 * written before is its <substitution>.
 */
void Mangler::prefix(Declaration enclosing)
{
    Scope region = enclosing.scope();
    if (is_std(enclosing)) {
        writer.write(itanium::Terminal::StStdPrefix);
        return;
    }
    if (substitution(enclosing))
        return;
    if (!region.is_global())
        prefix(*region.owner());
    unqualified_name(enclosing);
    candidates.append(enclosing.index());
}

/*
 * [abi:mangling-compression]:
 *
 *     <substitution> ::= S_
 *                    ::= S <seq-id> _
 *
 * "Logically, the substitutable components of a mangled name are
 * considered left-to-right ... each component is numbered": the first is
 * S_, the next S0_
 */
bool Mangler::substitution(Declaration entity)
{
    /* (its number: the candidates before it) */
    size_t number = 0;
    for (DeclarationIndex candidate : candidates) {
        if (candidate == entity.index()) {
            writer.substitution(number);
            return true;
        }
        number++;
    }
    return false;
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
 * a name that is an identifier: <source-name>; [impl.clang] (and GCC):
 * L before the name of a function or variable of internal linkage, so
 * that it differs from an external one of another unit
 */
void Mangler::unqualified_name(Declaration entity)
{
    if (entity.has_internal_linkage())
        writer.write(itanium::Terminal::LInternalLinkage);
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
    ParameterList parameters = function.parameters();
    if (parameters.empty() && !parameters.variadic()) {
        writer.write(itanium::Builtin::Void);
        return;
    }
    for (Parameter parameter : parameters)
        type(parameter.type);
    /* [abi:mangling-builtin]: "<builtin-type> ::= z  # ellipsis" */
    if (parameters.variadic())
        writer.write(itanium::Terminal::ZEllipsis);
}

/* [abi:mangling-builtin]: the code of a fundamental type sema2 declares
   ([dcl.type.simple] Table 14) */
static itanium::Builtin builtin(FundamentalType which)
{
    switch (which) {
    case FundamentalType::Void:
        return itanium::Builtin::Void;
    case FundamentalType::WcharT:
        return itanium::Builtin::WcharT;
    case FundamentalType::Bool:
        return itanium::Builtin::Bool;
    case FundamentalType::Char:
        return itanium::Builtin::Char;
    case FundamentalType::SignedChar:
        return itanium::Builtin::SignedChar;
    case FundamentalType::UnsignedChar:
        return itanium::Builtin::UnsignedChar;
    case FundamentalType::ShortInt:
        return itanium::Builtin::ShortInt;
    case FundamentalType::UnsignedShortInt:
        return itanium::Builtin::UnsignedShortInt;
    case FundamentalType::Int:
        return itanium::Builtin::Int;
    case FundamentalType::UnsignedInt:
        return itanium::Builtin::UnsignedInt;
    case FundamentalType::LongInt:
        return itanium::Builtin::LongInt;
    case FundamentalType::UnsignedLongInt:
        return itanium::Builtin::UnsignedLongInt;
    case FundamentalType::LongLongInt:
        return itanium::Builtin::LongLongInt;
    case FundamentalType::UnsignedLongLongInt:
        return itanium::Builtin::UnsignedLongLongInt;
    case FundamentalType::Float:
        return itanium::Builtin::Float;
    case FundamentalType::Double:
        return itanium::Builtin::Double;
    case FundamentalType::LongDouble:
        return itanium::Builtin::LongDouble;
    case FundamentalType::Char32T:
        return itanium::Builtin::Char32T;
    case FundamentalType::Char16T:
        return itanium::Builtin::Char16T;
    case FundamentalType::Char8T:
        return itanium::Builtin::Char8T;
    default:
        VBUG("a fundamental type Table 14 has no row of");
    }
}

/*
 * [abi:mangling-type]:
 *
 *     <type> ::= <builtin-type>
 *            ::= <class-enum-type>
 *            ::= <substitution>
 *
 * [abi:mangling.named]: "<class-enum-type> ::= <name>";
 * a class type is a substitution candidate once written
 */
void Mangler::type(Type written)
{
    switch (written.form()) {
    case TypeForm::Fundamental:
        writer.write(builtin(written.fundamental_type()));
        return;
    case TypeForm::Class: {
        Class class_ = *written.as_class();
        if (substitution(class_))
            return;
        name(class_);
        candidates.append(class_.index());
        return;
    }
    case TypeForm::Compound:
        /* [abi:mangling-type] <pointer-type> and its substitutions come
           with the first declarator that makes one (doc/PLAN-sema2.md T14) */
        VBUG("a compound type reached the mangler");
    }
}

} // namespace cplusplus::sema2
