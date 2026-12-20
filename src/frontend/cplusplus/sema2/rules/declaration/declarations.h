/*
 * declarations.h: the rules of [dcl] (doc/PLAN-sema2.md).
 */
#pragma once

#include <array>

#include "../../context/context.h"
#include "../../model/template.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

/* [dcl.meaning]: what a declarator declares, so far a name or "D1 ( )", a
   function of no parameters */
struct DeclaratorMeaning {
    SyntaxElement id; /* [dcl.meaning]/1: the declarator-id */
    bool function;    /* [dcl.fct]/1 */
};

/* [dcl.type.simple]: the fundamental type keywords of a
   decl-specifier-seq, counted */
class SimpleTypeKeywords
{
  public:
    /* the keywords Table 14 combines; Alone: one that is a row by itself
       (bool, float, void, wchar_t, char8_t, char16_t, char32_t) */
    enum class Keyword : uint8_t {
        Signed,
        Unsigned,
        Short,
        Long,
        Int,
        Char,
        Double,
        Alone,
        Count,
    };
    /* false: no keyword of Table 14's standard rows */
    bool add(StandardKeyword keyword);
    /* Table 14: the type of the row the keywords make, none if none */
    Optional<FundamentalType> type() const;

  private:
    uint32_t count(Keyword k) const
    {
        return counts[static_cast<size_t>(k)];
    }
    std::array<uint8_t, static_cast<size_t>(Keyword::Count)> counts{};
    FundamentalType alone_type = FundamentalType::None;
};

class DeclarationRules
{
  public:
    explicit DeclarationRules(Context &context) : context(context)
    {
    }
    /* [dcl.pre]/1: a declaration of the translation unit */
    void declaration(syntax::Declaration written);
    /* [dcl.pre]: a simple-declaration */
    void simple_declaration(syntax::SimpleDeclaration written);
    /* [dcl.fct.def.general] */
    Analysed<Function> function_definition(syntax::FunctionDefinition written);
    /* [namespace.def] */
    void named_namespace_definition(syntax::NamedNamespaceDefinition written);
    void nested_namespace_definition(syntax::NestedNamespaceDefinition written);
    /* [temp.pre] */
    void template_declaration(syntax::TemplateDeclaration written);

  private:
    /* [dcl.spec]: the type the decl-specifier-seq specifies */
    Analysed<Type> decl_specifier_seq(syntax::DeclSpecifierSeq written,
                                      bool declarators = true);
    /* [dcl.decl], [dcl.meaning] */
    Analysed<DeclaratorMeaning> declarator(SyntaxElement written);
    /* [dcl.fct]/4: parameters-and-qualifiers */
    bool parameters_and_qualifiers(syntax::ParametersAndQualifiers written);
    /* [dcl.decl]/3: one init-declarator of a declaration whose
       decl-specifiers specify `type` */
    void init_declarator(Type type, SyntaxElement written);
    /* [dcl.fct]: the function a function declarator declares, new or
       redeclared */
    Analysed<Function> function_declaration(SyntaxElement id, Type returns);
    /* [dcl.pre]/11: the variable an object declaration defines */
    Analysed<Variable> variable_definition(SyntaxElement id, Type type,
                                           SyntaxElement initializer);
    /* [dcl.fct.def.general]/1: function-body */
    Analysed<Statement> function_body(syntax::FunctionBody written,
                                      Type return_type);

    /* [namespace.def]/2, /5: the namespace a definition of this name
       extends, or a new one */
    Analysed<Namespace> namespace_named(SyntaxElement identifier, bool inline_);
    /* [namespace.def]/2: a namespace of this name introduced in the
       current namespace or in a member of its inline namespace set */
    Optional<Namespace> previous_namespace(Scope region, Name name);
    void nested_namespace(const OwnedArray<syntax::NestedNamespace> &path,
                          uint32_t i, Optional<syntax::DeclarationSeq> body);
    /* [namespace.def]/3: the declarations of a namespace-body */
    void namespace_body(Namespace entered,
                        Optional<syntax::DeclarationSeq> declarations);

    /* [class.pre]: the class a class-specifier defines, or an
       elaborated-type-specifier names or declares (alone: the whole
       declaration, no declarator) */
    Analysed<Class> class_specifier(syntax::ClassSpecifier written);
    Analysed<Class> elaborated_class(syntax::ElaboratedClassSpecifier written,
                                     bool declaration_alone);
    /* [dcl.type.simple]: the class a type-name names */
    Analysed<Type> type_name(SyntaxElement identifier);
    /* [class.pre]: the class a declaration of this name declares, new or
       redeclared */
    Analysed<Class> class_named(SyntaxElement key_at, SyntaxElement id,
                                ClassKey key, bool definition);
    /* [class.mem] */
    void member_specification(SyntaxRef written);
    void member_declaration(syntax::MemberSimpleDeclaration written);
    Analysed<DataMember> data_member(SyntaxElement id, Type type);
    /* [temp.param] */
    bool template_head(syntax::TemplateHead written,
                       OwnedArray<TemplateParameter> *parameters);
    bool template_parameter(syntax::TemplateParameter written,
                            OwnedArray<TemplateParameter> *parameters);
    bool type_parameter(syntax::TypeParameter written,
                        OwnedArray<TemplateParameter> *parameters);
    bool non_type_parameter(syntax::ParameterDeclaration written,
                            OwnedArray<TemplateParameter> *parameters);
    /* [temp.pre]/2: the declaration a template-declaration templates */
    void templated_simple_declaration(
        syntax::SimpleDeclaration written,
        const OwnedArray<TemplateParameter> &parameters);
    void templated_function_definition(
        syntax::FunctionDefinition written,
        const OwnedArray<TemplateParameter> &parameters);
    /* [temp.pre]: the template a declaration of this name declares, new
       or redeclared */
    Analysed<Template>
    template_named(SyntaxElement id, DeclarationKind templated,
                   const OwnedArray<TemplateParameter> &parameters,
                   bool definition);
    /* [temp.over.link]/6 */
    bool same_template_head(Template earlier,
                            const OwnedArray<TemplateParameter> &parameters);

    Context &context;
};

} // namespace cplusplus::sema2
