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
DeclarationRules::decl_specifier_seq(syntax::DeclSpecifierSeq written,
                                     bool declarators,
                                     Optional<bool &> typedef_)
{
    SimpleTypeKeywords keywords;
    /* a class type: a class-specifier, an elaborated-type-specifier, or a
       type-name ([dcl.type.simple]) */
    Optional<Type> named;
    for (SyntaxElement specifier : written.elements()) {
        if (specifier.is_node()) {
            using namespace syntax;
            auto specified = DeclSpecifier(specifier).visit(Overloaded{
                [&](DeclSpecifier s) -> Analysed<Class> {
                    return context.not_yet(s, syntax_kind_subclause(s.kind()),
                                           syntax_kind_name(s.kind()));
                },
                [&](ClassSpecifier s) -> Analysed<Class> {
                    return class_specifier(s);
                },
                [&](ElaboratedClassSpecifier s) -> Analysed<Class> {
                    return elaborated_class(s, !declarators);
                },
            });
            if (!specified)
                return none_value;
            named = Type::of_class(*specified);
            continue;
        }
        if (specifier.is_identifier()) {
            named = type_name(specifier);
            if (!named)
                return none_value;
            continue;
        }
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
        /* [dcl.typedef]/1: "it shall not be used in the decl-specifier-seq
           of a parameter-declaration nor in the decl-specifier-seq of a
           function-definition"; [temp.pre]/2: nor of a template's
           declaration */
        case StandardKeyword::Typedef:
            if (!typedef_)
                return context.ill_formed(specifier, "dcl.typedef",
                                          "typedef where no typedef-name "
                                          "can be declared");
            *typedef_ = true;
            continue;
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
        if (specifier.is(StandardKeyword::Auto))
            return context.not_yet(specifier, "dcl.spec.auto",
                                   "a placeholder type");
        if (!keywords.add(specifier.keyword()))
            return context.not_yet(specifier, "dcl.type.simple",
                                   "this type-specifier");
        /* [dcl.type]/2: "at most one defining-type-specifier", but for the
           combinations Table 14 has (checked after each keyword: the table
           is closed under taking a keyword away) */
        if (!keywords.type())
            return context.ill_formed(specifier, "dcl.type",
                                      "a type-specifier that cannot be "
                                      "combined with the ones before it");
    }
    /* (the parser gives no keyword beside a class: [dcl.type]/2) */
    if (named)
        return named;
    auto type = keywords.type();
    if (!type)
        return context.not_yet(written, "dcl.spec.auto",
                               "a declaration without a type-specifier");
    return Type::fundamental(*type);
}

/* [dcl.type.simple]/1: a type-name, an identifier; [class.name]/1: a
   class-name, found by unqualified name lookup ([basic.lookup.unqual]/1) */
Analysed<Type> DeclarationRules::type_name(SyntaxElement identifier)
{
    auto found = context.lookup(context.name(identifier));
    if (!found)
        return context.ill_formed(identifier, "basic.lookup.unqual",
                                  "a type-name that names nothing declared");
    /* [temp.dep.type]/1: inside a class template, its name is the current
       instantiation, a dependent type */
    if (found->as_class() && found->scope().is_template_parameters())
        return context.not_yet(identifier, "temp.dep.type",
                               "the current instantiation as a type");
    if (found->as_class())
        return Type::of_class(*found);
    if (auto aliased = found->as_type_alias())
        return aliased;
    if (found->as_template())
        return context.not_yet(identifier, "temp.names",
                               "a template-name as a type");
    /* [temp.param]/3: a type-parameter's identifier is a typedef-name of
       a type not known until instantiation */
    if (found->as_template_parameter() == TemplateParameterKind::Type)
        return context.not_yet(identifier, "temp.dep.type",
                               "a type that depends on a template parameter");
    return context.ill_formed(identifier, "dcl.type.simple",
                              "a type-name that names no type");
}

/* the keywords Table 14 is made of, each a 2-bit field of a key */
static constexpr StandardKeyword table_14_keywords[] = {
    StandardKeyword::Char,    StandardKeyword::Char8T,
    StandardKeyword::Char16T, StandardKeyword::Char32T,
    StandardKeyword::Bool,    StandardKeyword::Unsigned,
    StandardKeyword::Signed,  StandardKeyword::Int,
    StandardKeyword::Short,   StandardKeyword::Long,
    StandardKeyword::WcharT,  StandardKeyword::Float,
    StandardKeyword::Double,  StandardKeyword::Void,
};
static_assert(2 * std::size(table_14_keywords) <= 32);

/* the field of a keyword in a key; 32 (no field: a shift by it is no
   constant expression) for a keyword not among them */
static constexpr uint32_t field_of(StandardKeyword keyword)
{
    uint32_t field = 0;
    for (StandardKeyword k : table_14_keywords) {
        if (k == keyword)
            return field;
        field += 2;
    }
    return 32;
}

/* a row's key: its keywords counted, each in its field */
static constexpr uint32_t key_of(std::initializer_list<StandardKeyword> row)
{
    uint32_t key = 0;
    for (StandardKeyword k : row)
        key += 1u << field_of(k);
    return key;
}

/* [dcl.type.simple]/2, Table 14 "simple-type-specifiers and the types they
   specify": its rows of keywords, in the table's order (the rows of a
   type-name, simple-template-id, decltype-specifier, placeholder and
   template-name are rules of their own) */
using Kw = StandardKeyword;
static constexpr struct {
    uint32_t key;
    FundamentalType type;
} table_14[] = {
    {key_of({Kw::Char}), FundamentalType::Char},
    {key_of({Kw::Unsigned, Kw::Char}), FundamentalType::UnsignedChar},
    {key_of({Kw::Signed, Kw::Char}), FundamentalType::SignedChar},
    {key_of({Kw::Char8T}), FundamentalType::Char8T},
    {key_of({Kw::Char16T}), FundamentalType::Char16T},
    {key_of({Kw::Char32T}), FundamentalType::Char32T},
    {key_of({Kw::Bool}), FundamentalType::Bool},
    {key_of({Kw::Unsigned}), FundamentalType::UnsignedInt},
    {key_of({Kw::Unsigned, Kw::Int}), FundamentalType::UnsignedInt},
    {key_of({Kw::Signed}), FundamentalType::Int},
    {key_of({Kw::Signed, Kw::Int}), FundamentalType::Int},
    {key_of({Kw::Int}), FundamentalType::Int},
    {key_of({Kw::Unsigned, Kw::Short, Kw::Int}),
     FundamentalType::UnsignedShortInt},
    {key_of({Kw::Unsigned, Kw::Short}), FundamentalType::UnsignedShortInt},
    {key_of({Kw::Unsigned, Kw::Long, Kw::Int}),
     FundamentalType::UnsignedLongInt},
    {key_of({Kw::Unsigned, Kw::Long}), FundamentalType::UnsignedLongInt},
    {key_of({Kw::Unsigned, Kw::Long, Kw::Long, Kw::Int}),
     FundamentalType::UnsignedLongLongInt},
    {key_of({Kw::Unsigned, Kw::Long, Kw::Long}),
     FundamentalType::UnsignedLongLongInt},
    {key_of({Kw::Signed, Kw::Long, Kw::Int}), FundamentalType::LongInt},
    {key_of({Kw::Signed, Kw::Long}), FundamentalType::LongInt},
    {key_of({Kw::Signed, Kw::Long, Kw::Long, Kw::Int}),
     FundamentalType::LongLongInt},
    {key_of({Kw::Signed, Kw::Long, Kw::Long}), FundamentalType::LongLongInt},
    {key_of({Kw::Long, Kw::Long, Kw::Int}), FundamentalType::LongLongInt},
    {key_of({Kw::Long, Kw::Long}), FundamentalType::LongLongInt},
    {key_of({Kw::Long, Kw::Int}), FundamentalType::LongInt},
    {key_of({Kw::Long}), FundamentalType::LongInt},
    {key_of({Kw::Signed, Kw::Short, Kw::Int}), FundamentalType::ShortInt},
    {key_of({Kw::Signed, Kw::Short}), FundamentalType::ShortInt},
    {key_of({Kw::Short, Kw::Int}), FundamentalType::ShortInt},
    {key_of({Kw::Short}), FundamentalType::ShortInt},
    {key_of({Kw::WcharT}), FundamentalType::WcharT},
    {key_of({Kw::Float}), FundamentalType::Float},
    {key_of({Kw::Double}), FundamentalType::Double},
    {key_of({Kw::Long, Kw::Double}), FundamentalType::LongDouble},
    {key_of({Kw::Void}), FundamentalType::Void},
};

static constexpr bool is_row(uint32_t key)
{
    for (const auto &row : table_14)
        if (row.key == key)
            return true;
    return false;
}

/* the table is closed under taking a keyword away (every part of a row is
   a row): a decl-specifier-seq that is no row yet can become none, so the
   [dcl.type]/2 check can be made after each keyword */
static constexpr bool table_14_is_closed()
{
    for (const auto &row : table_14)
        for (uint32_t field = 0; field < 32; field += 2)
            if (((row.key >> field) & 3) && !is_row(row.key - (1u << field)) &&
                row.key != 1u << field)
                return false;
    return true;
}
static_assert(table_14_is_closed());

bool SimpleTypeKeywords::add(StandardKeyword keyword)
{
    uint32_t field = field_of(keyword);
    if (field == 32)
        return false;
    /* (a field saturates: three of a keyword are no row) */
    if (((key >> field) & 3) < 3)
        key += 1u << field;
    return true;
}

Optional<FundamentalType> SimpleTypeKeywords::type() const
{
    for (const auto &row : table_14)
        if (row.key == key)
            return row.type;
    return none_value;
}

} // namespace cplusplus::sema2
