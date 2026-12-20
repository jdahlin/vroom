/*
 * decl-specifier.cpp: [dcl.spec] Specifiers, [dcl.type.simple] Simple type
 * specifiers.
 *
 *     decl-specifier:
 *         storage-class-specifier
 *         defining-type-specifier
 *         function-specifier
 *         friend
 *         typedef
 *         constexpr
 *         consteval
 *         constinit
 *         inline
 */
#include "declarations.h"

namespace cplusplus::sema2
{

Analysed<Type>
DeclarationRules::decl_specifier_seq(syntax::DeclSpecifierSeq written)
{
    Optional<Type> type;
    for (SyntaxElement specifier : written.elements()) {
        if (specifier.is_node())
            return context.not_yet(specifier,
                                   syntax_kind_subclause(specifier.kind()),
                                   syntax_kind_name(specifier.kind()));
        switch (specifier.keyword()) {
        /* [dcl.stc] */
        case StandardKeyword::Static:
        case StandardKeyword::Extern:
        case StandardKeyword::ThreadLocal:
        case StandardKeyword::Mutable:
        case StandardKeyword::Register:
            return context.not_yet(specifier, "dcl.stc",
                                   "a storage-class-specifier");
        /* [dcl.fct.spec] */
        case StandardKeyword::Virtual:
        case StandardKeyword::Explicit:
            return context.not_yet(specifier, "dcl.fct.spec",
                                   "a function-specifier");
        case StandardKeyword::Friend:
            return context.not_yet(specifier, "class.friend", "friend");
        case StandardKeyword::Typedef:
            return context.not_yet(specifier, "dcl.typedef", "typedef");
        case StandardKeyword::Constexpr:
        case StandardKeyword::Consteval:
            return context.not_yet(specifier, "dcl.constexpr",
                                   "constexpr and consteval");
        case StandardKeyword::Constinit:
            return context.not_yet(specifier, "dcl.constinit", "constinit");
        case StandardKeyword::Inline:
            return context.not_yet(specifier, "dcl.inline", "inline");
        /* [dcl.type.cv] */
        case StandardKeyword::Const:
        case StandardKeyword::Volatile:
            return context.not_yet(specifier, "dcl.type.cv", "a cv-qualifier");
        default:
            break;
        }
        /* [dcl.type]/2: "As a general rule, at most one
           defining-type-specifier is allowed in the complete
           decl-specifier-seq", but for the combinations of Table 14 */
        if (type)
            return context.not_yet(specifier, "dcl.type.simple",
                                   "a combination of type-specifiers");
        type = simple_type_specifier(specifier);
        if (!type)
            return none_value;
    }
    if (!type)
        return context.not_yet(written, "dcl.spec.auto",
                               "a declaration without a type-specifier");
    return type;
}

/* [dcl.type.simple]/2, Table 14: the type each simple-type-specifier
   names */
Analysed<Type> DeclarationRules::simple_type_specifier(SyntaxElement keyword)
{
    switch (keyword.keyword()) {
    case StandardKeyword::Int:
        return Type::fundamental(FundamentalType::Int);
    case StandardKeyword::Char:
    case StandardKeyword::Char8T:
    case StandardKeyword::Char16T:
    case StandardKeyword::Char32T:
    case StandardKeyword::WcharT:
    case StandardKeyword::Bool:
    case StandardKeyword::Short:
    case StandardKeyword::Long:
    case StandardKeyword::Signed:
    case StandardKeyword::Unsigned:
    case StandardKeyword::Float:
    case StandardKeyword::Double:
    case StandardKeyword::Void:
        return context.not_yet(keyword, "basic.fundamental",
                               "this fundamental type");
    case StandardKeyword::Auto:
        return context.not_yet(keyword, "dcl.spec.auto", "a placeholder type");
    default:
        return context.not_yet(keyword, "dcl.type.simple",
                               "this type-specifier");
    }
}

} // namespace cplusplus::sema2
