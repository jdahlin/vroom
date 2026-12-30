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
module;

#include <stddef.h>
#include <stdint.h>
#include <string_view>

module cplusplus;

import :internal;
import :rules_declaration;
import :rules_expression;
import :rules_module;
import :rules_basic;
import :rules_template;

extern "C++" {

namespace cplusplus::sema
{

/* a declaration that holds others, each a recovery point of its own */
static bool holds_declarations(SyntaxKind kind)
{
    switch (kind) {
    case SyntaxKind::NamedNamespaceDefinition:
    case SyntaxKind::NestedNamespaceDefinition:
    case SyntaxKind::UnnamedNamespaceDefinition:
    case SyntaxKind::LinkageSpecification:
    case SyntaxKind::ExportDeclaration:
        return true;
    default:
        return false;
    }
}

void DeclarationRules::declaration(syntax::Declaration written)
{
    if (context.lost_module())
        return;
    /* after syntax errors, a declaration the parser did not finish is
       reported already; a use of what it declares is no second error */
    bool holds = holds_declarations(written.kind());
    if (context.after_syntax_errors && !holds &&
        !syntax::parsed_completely(context.scratch, written)) {
        context.names_refused(written);
        return;
    }
    uint32_t refusals = context.refusals();
    uint32_t errors = context.errors();
    Optional<Declaration> last = context.scope().last();
    PackNames own(context);
    SymbolPragmaRules(context).before(written);
    Optional<uint32_t> repeatable;
    if (context.several_module_units() && !holds &&
        context.scope().kind() == ScopeKind::Namespace) {
        repeatable = ModuleRules(context).repeats(written);
        if (repeatable && *repeatable == ModuleRules::repeated)
            return;
    }
    DeprecatedUses uses(context);
    DeclarationIndex first = context.next_declaration();
    analyse_declaration(written);
    if (repeatable)
        context.repeated_declares(*repeatable, first);
    (void)ConstantExpressionRules(context).check_invocations(
        context.enclosing_function());
    if (holds)
        return;
    /* (an ill-formed one that declared nothing: its name is not reported
       again where it is used) */
    bool failed = context.errors() != errors && context.scope().last() == last;
    if (context.refusals() != refusals)
        context.names_refused(written);
    else if (failed)
        context.names_refused(written, {.why = Failure::Diagnosed});
    /* (what __extension__ is before is looked at as a declaration itself) */
    if (context.exports() &&
        written.kind() != SyntaxKind::GnuExtensionDeclaration)
        ModuleRules(context).exported_names(last);
}

void DeclarationRules::analyse_declaration(syntax::Declaration written)
{
    written.visit(Overloaded{
        /* what the parser kept as tokens: its reason is in its note */
        [&](syntax::Declaration d) {
            /* (the parser reported it) */
            if (d.kind() == SyntaxKind::Erroneous)
                return;
            if (!QualifiedNameRules(context).kept_names(d))
                return;
            context.not_yet(d, "dcl.pre",
                            "a declaration the parser kept as "
                            "tokens");
        },
        /* [dcl.pre]/7: "An empty-declaration has no effect." */
        [&](EmptyDeclaration) {},
        /* (a recovery point: a declaration that fails is reported, and
           the next declaration is analysed) */
        [&](FunctionDefinition d) {
            if (!TemplateDeclarationRules(*this)
                     .abbreviated_template(d)
                     .declared)
                (void)FunctionDefinitionRules(*this).function_definition(d);
        },
        [&](SimpleDeclaration d) {
            if (!TemplateDeclarationRules(*this)
                     .abbreviated_template(d)
                     .declared)
                (void)simple_declaration(d);
        },
        [&](StaticAssertDeclaration d) {
            (void)StaticAssertRules(context).static_assert_declaration(d);
        },
        /* [dcl.pre]/3: "Except where otherwise specified, the meaning of
           an attribute-declaration is implementation-defined": its
           attributes appertain to nothing */
        [&](AttributeDeclaration d) {
            (void)attributes(context, d.attribute_specifier_seq(),
                             AttributeSubject::Nothing);
        },
        [&](AliasDeclaration d) { (void)alias_declaration(d); },
        [&](OpaqueEnumDeclaration d) {
            (void)EnumerationRules(*this).opaque_enum_declaration(d);
        },
        [&](UsingEnumDeclaration d) {
            (void)EnumerationRules(*this).using_enum_declaration(d);
        },
        [&](AsmDeclaration d) {
            /* [dcl.asm]/1: "its meaning is implementation-defined":
               ([ext:gnu_asm_statements]) assembled with the translation unit */
            context.file_assemblies.append(
                {.text = context.string_literal_units(d.string_literal()),
                 .where = context.location(d)});
        },
        [&](ClangObjectiveCInterface d) { objective_c_interface(d); },
        [&](LinkageSpecification d) { linkage_specification(d); },
        [&](NamedNamespaceDefinition d) { named_namespace_definition(d); },
        [&](UnnamedNamespaceDefinition d) { unnamed_namespace_definition(d); },
        [&](NestedNamespaceDefinition d) { nested_namespace_definition(d); },
        [&](NamespaceAliasDefinition d) {
            (void)UsingRules(context).namespace_alias_definition(d);
        },
        [&](UsingDirective d) { (void)UsingRules(context).using_directive(d); },
        [&](UsingDeclaration d) {
            (void)UsingRules(context).using_declaration(d);
        },
        [&](TemplateDeclaration d) {
            TemplateDeclarationRules(*this).template_declaration(d);
        },
        [&](ExplicitInstantiation d) {
            (void)TemplateDeclarationRules(*this).explicit_instantiation(d);
        },
        [&](ExplicitSpecialization d) {
            Optional<MemberFunctionBody> none;
            (void)SpecializationRules(*this).explicit_specialization(d, none);
        },
        [&](DeductionGuide d) {
            ScratchFrame<TemplateParameter> none(context.scratch);
            TemplateDeclarationRules(*this).deduction_guide(d, none, {});
        },
        [&](ExportDeclaration d) {
            ModuleRules(context).export_declaration(d);
        },
        [&](ModuleImportDeclaration d) {
            ModuleRules(context).import_declaration(d);
        },
        [&](GnuExtensionDeclaration d) {
            /* [ext:gnu_extension_keyword]: it silences warnings of
               extensions, else the declaration alone.  [impl.clang]: inline
               or static before template is ignored (Parser::declaration) */
            SyntaxElement prefix = syntax::extension_prefix(d);
            const char *ignored = "";
            if (prefix.is(StandardKeyword::Inline))
                ignored = "inline";
            else if (prefix.is(StandardKeyword::Static))
                ignored = "static";
            if (*ignored)
                context.warning(context.location(prefix),
                                "static-inline-explicit-instantiation",
                                "ignoring '{}' keyword on explicit template "
                                "instantiation",
                                ignored);
            declaration(syntax::Declaration(syntax::extended(d)));
        },
    });
}

} // namespace cplusplus::sema

namespace cplusplus::sema
{

/* [ext:clang_objective_c]: the class is one of an unknown layout, as those of
   the runtime are: its objects are used through pointers.  The messages are
   clang's */
void DeclarationRules::objective_c_interface(ClangObjectiveCInterface written)
{
    const SyntaxElement identifier = syntax::objective_c_class_name(written);
    const Name name = context.name(identifier);
    if (context.scope() != context.global_scope()) {
        context.ill_formed(identifier, "ext.clang",
                           "Objective-C declarations may only appear in global "
                           "scope");
        return;
    }
    if (auto before = context.scope().find(name)) {
        bool same_kind = false;
        for (DeclarationIndex c : context.objective_c_classes)
            same_kind = same_kind || c == before->index();
        if (same_kind)
            context.ill_formed(written, "ext.clang",
                               "duplicate interface definition for class '{}'",
                               name);
        else
            context.ill_formed(identifier, "ext.clang",
                               "redefinition of '{}' as different kind of "
                               "symbol",
                               name);
        context.note(before->where(), "previous definition is here");
        return;
    }
    const Class declared = context.declare_class(context.location(identifier),
                                                 name, ClassKey::Struct);
    context.objective_c_classes.append(declared.index());
}

/* whether the characters of the string-literal are `name` */
static bool names_language(const Context &context, SyntaxElement literal,
                           std::string_view name)
{
    if (!literal.is_token())
        return false;
    StringUnits units = context.string_literal_units(literal);
    if (units.count != name.size())
        return false;
    for (uint32_t i = 0; i < name.size(); i++)
        if (context.code_unit(units, i) != static_cast<uint32_t>(name[i]))
            return false;
    return true;
}

/* [dcl.link]/3: "Every implementation shall provide for linkage to
   functions written in the C programming language, "C", and linkage to
   C++ functions, "C++"" (another language is clang's error) */
void DeclarationRules::linkage_specification(LinkageSpecification written)
{
    SyntaxElement language = written.string_literal();
    /* (whatever its prefix: [impl.clang]) */
    bool c = names_language(context, language, "C");
    bool cxx = names_language(context, language, "C++");
    if (!c && !cxx) {
        context.ill_formed(language, "dcl.link", "unknown linkage language");
        return;
    }
    /* extern string-literal { declaration-seq_opt }, or extern
       string-literal name-declaration: its declaration directly
       contained */
    syntax::LinkageBody body = syntax::linkage_body(written);
    if (!body.contained)
        return;
    bool attached = context.attaches_to_module();
    {
        LinkageSpecified specified(context, c, !body.braced, true);
        /* (what is instantiated from here is attached as this is) */
        if (attached)
            context.enter_module_text(SyntaxRef(written).first_token());
        if (!body.braced) {
            declaration(syntax::Declaration(body.contained));
        } else {
            for (syntax::Declaration d :
                 DeclarationSeq(body.contained).declarations()) {
                context.begins(context.location(d));
                declaration(d);
            }
        }
    }
    if (attached)
        context.enter_module_text(SyntaxRef(written).end_token());
}

} // namespace cplusplus::sema

} // extern "C++"
