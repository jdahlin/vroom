/*
 * declaration.cpp: [dcl.pre] Preamble.
 *
 *     declaration:
 *         block-declaration
 *         nodeclspec-function-declaration
 *         function-definition
 *         template-declaration
 *         deduction-guide
 *         explicit-instantiation
 *         explicit-specialization
 *         export-declaration
 *         linkage-specification
 *         namespace-definition
 *         empty-declaration
 *         attribute-declaration
 *         module-import-declaration
 *
 * (the parse gives block-declaration's and namespace-definition's
 * alternatives themselves)
 */
#include "declarations.h"

namespace cplusplus::sema2
{

void DeclarationRules::declaration(syntax::Declaration written)
{
    written.visit(Overloaded{
        /* what the parser kept as tokens: its reason is in its note */
        [&](syntax::Declaration d) {
            context.not_yet(d, "dcl.pre",
                            "a declaration the parser kept as "
                            "tokens");
        },
        /* [dcl.pre]/7: "An empty-declaration has no effect." */
        [&](EmptyDeclaration) {},
        /* (a recovery point: a declaration that fails is reported, and
           the next declaration is analysed) */
        [&](FunctionDefinition d) { (void)function_definition(d); },
        [&](SimpleDeclaration d) { (void)simple_declaration(d); },
        [&](StaticAssertDeclaration d) { (void)static_assert_declaration(d); },
        [&](AttributeDeclaration d) {
            context.not_yet(d, "dcl.pre", "an attribute-declaration");
        },
        [&](AliasDeclaration d) { (void)alias_declaration(d); },
        [&](OpaqueEnumDeclaration d) {
            context.not_yet(d, "dcl.enum", "an opaque-enum-declaration");
        },
        [&](UsingEnumDeclaration d) {
            context.not_yet(d, "enum.udecl", "a using-enum-declaration");
        },
        [&](AsmDeclaration d) {
            context.not_yet(d, "dcl.asm", "an asm-declaration");
        },
        [&](LinkageSpecification d) { linkage_specification(d); },
        [&](NamedNamespaceDefinition d) { named_namespace_definition(d); },
        [&](UnnamedNamespaceDefinition d) {
            context.not_yet(d, "namespace.unnamed",
                            "an unnamed-namespace-definition");
        },
        [&](NestedNamespaceDefinition d) { nested_namespace_definition(d); },
        [&](NamespaceAliasDefinition d) {
            context.not_yet(d, "namespace.alias",
                            "a namespace-alias-definition");
        },
        [&](UsingDirective d) {
            context.not_yet(d, "namespace.udir", "a using-directive");
        },
        [&](UsingDeclaration d) {
            context.not_yet(d, "namespace.udecl", "a using-declaration");
        },
        [&](TemplateDeclaration d) { template_declaration(d); },
        [&](ExplicitInstantiation d) {
            context.not_yet(d, "temp.explicit", "an explicit-instantiation");
        },
        [&](ExplicitSpecialization d) {
            context.not_yet(d, "temp.expl.spec", "an explicit-specialization");
        },
        [&](DeductionGuide d) {
            context.not_yet(d, "temp.deduct.guide", "a deduction-guide");
        },
        [&](ExportDeclaration d) {
            context.not_yet(d, "module.interface", "an export-declaration");
        },
        [&](ModuleImportDeclaration d) {
            context.not_yet(d, "module.import", "a module-import-declaration");
        },
        [&](GnuExtensionDeclaration d) {
            context.not_yet(d, "ext:gnu_extension_keyword", "__extension__");
        },
    });
}

} // namespace cplusplus::sema2

namespace cplusplus::sema2
{

/* [dcl.link]/3: "Every implementation shall provide for linkage to
   functions written in the C programming language, "C", and linkage to
   C++ functions, "C++"" (another language is clang's error) */
void DeclarationRules::linkage_specification(LinkageSpecification written)
{
    SyntaxElement language = written.string_literal();
    std::array<char, 16> text{};
    common::Buffer spelled{};
    buffer_fixed(&spelled, text.data(), text.size() - 1);
    size_t n = context.spelling(language, &spelled);
    bool c = !spelled.failed && n == 3 && !memcmp(spelled.p, "\"C\"", 3);
    bool cxx = !spelled.failed && n == 5 && !memcmp(spelled.p, "\"C++\"", 5);
    if (!c && !cxx) {
        context.ill_formed(language, "dcl.link", "unknown linkage language");
        return;
    }
    /* extern string-literal { declaration-seq_opt }, or extern
       string-literal name-declaration: its declaration directly
       contained */
    bool braced = false;
    for (SyntaxElement e : written.elements()) {
        if (e.is(PreprocessingOpOrPunc::LeftBrace))
            braced = true;
        if (e.is_token())
            continue;
        LinkageSpecified specified(context, c, !braced);
        if (braced) {
            for (SyntaxElement d : e.elements())
                declaration(syntax::Declaration(d));
            continue;
        }
        declaration(syntax::Declaration(e));
    }
}

} // namespace cplusplus::sema2
