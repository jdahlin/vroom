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
        [&](StaticAssertDeclaration d) {
            context.not_yet(d, "dcl.pre", "a static_assert-declaration");
        },
        [&](AttributeDeclaration d) {
            context.not_yet(d, "dcl.pre", "an attribute-declaration");
        },
        [&](AliasDeclaration d) {
            context.not_yet(d, "dcl.typedef", "an alias-declaration");
        },
        [&](OpaqueEnumDeclaration d) {
            context.not_yet(d, "dcl.enum", "an opaque-enum-declaration");
        },
        [&](UsingEnumDeclaration d) {
            context.not_yet(d, "enum.udecl", "a using-enum-declaration");
        },
        [&](AsmDeclaration d) {
            context.not_yet(d, "dcl.asm", "an asm-declaration");
        },
        [&](LinkageSpecification d) {
            context.not_yet(d, "dcl.link", "a linkage-specification");
        },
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
