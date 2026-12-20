/*
 * declarator.cpp: [dcl.decl] Declarators, [dcl.fct] Functions.
 *
 *     declarator:
 *         ptr-declarator
 *         noptr-declarator parameters-and-qualifiers trailing-return-type
 *     noptr-declarator:
 *         declarator-id attribute-specifier-seq_opt
 *         noptr-declarator parameters-and-qualifiers
 *         noptr-declarator [ constant-expression_opt ] attribute-specifier-seq_opt
 *         ( ptr-declarator )
 *     parameters-and-qualifiers:
 *         ( parameter-declaration-clause ) cv-qualifier-seq_opt
 *             ref-qualifier_opt noexcept-specifier_opt attribute-specifier-seq_opt
 */
#include "declarations.h"

namespace cplusplus::sema2
{

/* [dcl.fct]/1: "In a declaration T D where D has the form
       D1 ( parameter-declaration-clause ) cv-qualifier-seq_opt
           ref-qualifier_opt noexcept-specifier_opt
           attribute-specifier-seq_opt
   ... the type of the declarator-id in D is 'derived-declarator-type-list
   noexcept_opt function of (parameter-type-list) cv-qualifier-seq_opt
   ref-qualifier_opt returning T'" */
Analysed<FunctionDeclarator>
DeclarationRules::function_declarator(SyntaxElement written)
{
    using namespace syntax;
    if (written.is_token())
        return context.not_yet(written, "dcl.fct.def.general",
                               "a function definition whose declarator "
                               "declares no function");
    return syntax::Declarator(written).visit(Overloaded{
        [&](syntax::Declarator d) -> Analysed<FunctionDeclarator> {
            return context.not_yet(d, "dcl.decl", "this declarator");
        },
        [&](SuffixedDeclarator d) -> Analysed<FunctionDeclarator> {
            if (!d.parameters_and_qualifiers())
                return context.not_yet(d, "dcl.array", "an array declarator");
            if (!parameters_and_qualifiers(d.parameters_and_qualifiers()))
                return none_value;
            /* D1 is the declarator-id: a function of a name (a pointer
               to function, D1 parenthesized, is another declarator) */
            SyntaxElement d1 = declarator_before_parameters(d);
            if (!d1.is_identifier())
                return context.not_yet(d1, "dcl.meaning", "this declarator-id");
            return FunctionDeclarator{.name = d1.token()};
        },
        [&](TrailingReturnDeclarator d) -> Analysed<FunctionDeclarator> {
            return context.not_yet(d, "dcl.fct", "a trailing-return-type");
        },
        [&](PointerDeclarator d) -> Analysed<FunctionDeclarator> {
            return context.not_yet(d, "dcl.ptr", "a ptr-declarator");
        },
        [&](PackDeclaratorId d) -> Analysed<FunctionDeclarator> {
            return context.not_yet(d, "temp.variadic", "a pack declarator");
        },
        [&](QualifiedId d) -> Analysed<FunctionDeclarator> {
            return context.not_yet(d, "dcl.meaning", "a qualified name");
        },
        [&](DestructorTypeId d) -> Analysed<FunctionDeclarator> {
            return context.not_yet(d, "class.dtor", "a destructor");
        },
        [&](OperatorFunctionId d) -> Analysed<FunctionDeclarator> {
            return context.not_yet(d, "over.oper", "an operator function");
        },
        [&](LiteralOperatorId d) -> Analysed<FunctionDeclarator> {
            return context.not_yet(d, "over.literal", "a literal operator");
        },
        [&](ConversionFunctionId d) -> Analysed<FunctionDeclarator> {
            return context.not_yet(d, "class.conv.fct",
                                   "a conversion function");
        },
        [&](SimpleTemplateId d) -> Analysed<FunctionDeclarator> {
            return context.not_yet(d, "temp.names", "a template-id");
        },
        [&](OperatorTemplateId d) -> Analysed<FunctionDeclarator> {
            return context.not_yet(d, "temp.names", "a template-id");
        },
    });
}

/* false, after the refusal `diagnosed` */
static bool refused(NoneT diagnosed)
{
    (void)diagnosed;
    return false;
}

/* [dcl.fct]/4: "If the parameter-declaration-clause is empty, the function
   takes no arguments." */
bool DeclarationRules::parameters_and_qualifiers(
    syntax::ParametersAndQualifiers written)
{
    if (written.parameter_declaration_clause())
        return refused(context.not_yet(written.parameter_declaration_clause(),
                                       "dcl.fct", "parameters"));
    if (written.cv_qualifier_seq())
        return refused(context.not_yet(written.cv_qualifier_seq(), "class.this",
                                       "a cv-qualifier-seq"));
    if (written.noexcept_specifier())
        return refused(context.not_yet(written.noexcept_specifier(),
                                       "except.spec", "a noexcept-specifier"));
    /* (the ref-qualifier is a token after the parenthesis) */
    if (!written.back().is(PreprocessingOpOrPunc::RightParenthesis))
        return refused(context.not_yet(written.back(), "class.mfct.non.static",
                                       "a ref-qualifier"));
    if (written.attribute_specifier_seq())
        return refused(context.not_yet(written.attribute_specifier_seq(),
                                       "dcl.attr.grammar", "an attribute"));
    return true;
}

} // namespace cplusplus::sema2
