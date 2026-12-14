/*
 * module-unit.cpp: [module] Modules: [module.unit] Module units and
 * purviews, [module.interface] Export declaration, [module.import] Import
 * declaration, [module.global.frag] and [module.private.frag].
 *
 * The keywords: [lex.pptoken] export-keyword, import-keyword and
 * module-keyword are the preprocessing tokens phase 4 makes of export,
 * import and module at the start of a line that [cpp.module] and
 * [cpp.import] recognize; phase 7 gives them no token kind, so the parser
 * reads them by their preprocessing kind (at_phase4_keyword).  export
 * anywhere else is the keyword of [lex.key].  P1103R3 (C++20).
 */
#include "../../cplusplus-internal.h"

namespace cplusplus
{

bool Parser::at_phase4_keyword(PreprocessingTokenKind kind, unsigned ahead)
{
    if (tokens.at_end(position + ahead))
        return false;
    return peek(ahead).preprocessing_kind == kind;
}

bool Parser::at_module_declaration()
{
    if (at_phase4_keyword(PreprocessingTokenKind::ExportKeyword))
        return at_phase4_keyword(PreprocessingTokenKind::ModuleKeyword, 1);
    return at_phase4_keyword(PreprocessingTokenKind::ModuleKeyword) &&
           !at(PreprocessingOpOrPunc::Semicolon, 1) &&
           !at(PreprocessingOpOrPunc::Colon, 1);
}

bool Parser::at_private_module_fragment()
{
    return at_phase4_keyword(PreprocessingTokenKind::ModuleKeyword) &&
           at(PreprocessingOpOrPunc::Colon, 1) &&
           at(StandardKeyword::Private, 2);
}

/*
 * [module.unit]/1:
 *
 *     module-name:
 *         module-name-qualifier_opt identifier
 *
 *     module-name-qualifier:
 *         identifier .
 *         module-name-qualifier identifier .
 *
 * "The identifiers module and import shall not appear as identifiers in a
 * module-name or module-partition."  A module-name-qualifier and a
 * module-name of one identifier pass through.
 */
NodeIndex Parser::module_name()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    size_t qualifier_mark = begin_node();
    unsigned identifiers = 0;
    for (;;) {
        if (!at_identifier())
            return expected("an identifier in the module-name", "module.unit");
        if (at_word("module") || at_word("import"))
            return violates("no module or import in a module-name",
                            "module.unit", position);
        add_token();
        identifiers++;
        if (!at(PreprocessingOpOrPunc::Dot))
            break;
        add_token();
        finish_node(SyntaxKind::ModuleNameQualifier, qualifier_mark, first);
    }
    if (identifiers == 1)
        return nullptr;
    return finish_node(SyntaxKind::ModuleName, mark, first);
}

/*
 *     module-partition:
 *         : module-name-qualifier_opt identifier
 */
NodeIndex Parser::module_partition()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* : */
    module_name();
    if (failed())
        return nullptr;
    return finish_node(SyntaxKind::ModulePartition, mark, first);
}

/*
 * [module.unit]/1:
 *
 *     module-declaration:
 *         export-keyword_opt module-keyword module-name module-partition_opt attribute-specifier-seq_opt ;
 */
NodeIndex Parser::module_declaration()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    if (at_phase4_keyword(PreprocessingTokenKind::ExportKeyword))
        add_token();
    add_token(); /* module-keyword */
    module_name();
    if (failed())
        return nullptr;
    if (at(PreprocessingOpOrPunc::Colon)) {
        module_partition();
        if (failed())
            return nullptr;
    }
    attribute_specifier_seq();
    if (failed())
        return nullptr;
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the module-declaration", "module.unit");
    return finish_node(SyntaxKind::ModuleDeclaration, mark, first);
}

/*
 * [module.import]:
 *
 *     module-import-declaration:
 *         import-keyword module-name attribute-specifier-seq_opt ;
 *         import-keyword module-partition attribute-specifier-seq_opt ;
 *         import-keyword header-name attribute-specifier-seq_opt ;
 *
 * /1: "A module-import-declaration shall only appear at global namespace
 * scope."
 */
NodeIndex Parser::module_import_declaration()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    if (names.current() != DeclaredNames::global_namespace)
        return violates("a module-import-declaration only at global "
                        "namespace scope",
                        "module.import", position);
    add_token(); /* import-keyword */
    if (at(PreprocessingOpOrPunc::Colon)) {
        module_partition();
    } else if (at_phase4_keyword(PreprocessingTokenKind::HeaderName)) {
        add_token();
    } else {
        module_name();
    }
    if (failed())
        return nullptr;
    attribute_specifier_seq();
    if (failed())
        return nullptr;
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after the module-import-declaration",
                        "module.import");
    return finish_node(SyntaxKind::ModuleImportDeclaration, mark, first);
}

/*
 * [module.interface]:
 *
 *     export-declaration:
 *         export declaration
 *         export { declaration-seq_opt }
 *         export-keyword module-import-declaration
 *
 * /1: "An export-declaration shall appear only at namespace scope ... An
 * export-declaration does not establish a scope and its declaration or
 * declaration-seq shall not contain an export-declaration or
 * module-import-declaration."  Before C++20 export is the keyword of
 * C++98's exported templates ([diff.cpp03.temp]/1: removed in C++11), and
 * reserved after: clang's extension of C++98, P9's.
 */
NodeIndex Parser::export_declaration()
{
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    if (!b.has(LanguageFeature::Modules)) {
        if (at(StandardKeyword::Template, 1))
            return beyond_this_step();
        return expected("template after export", "diff.cpp03.temp");
    }
    size_t mark = begin_node();
    TokenIndex first = position;
    if (in_export_declaration)
        return violates("no export-declaration in an export-declaration",
                        "module.interface", position);
    bool keyword = at_phase4_keyword(PreprocessingTokenKind::ExportKeyword);
    add_token(); /* export */
    FlagSet inside(in_export_declaration, true);
    if (keyword) {
        if (!at_phase4_keyword(PreprocessingTokenKind::ImportKeyword))
            return expected("import after export", "module.interface");
        module_import_declaration();
    } else if (at_phase4_keyword(PreprocessingTokenKind::ImportKeyword) ||
               at_phase4_keyword(PreprocessingTokenKind::ModuleKeyword)) {
        return expected("a declaration after export", "module.interface");
    } else if (at(PreprocessingOpOrPunc::LeftBrace)) {
        add_token();
        declaration_seq(true);
        if (!accept(PreprocessingOpOrPunc::RightBrace))
            return expected("'}' to end the export-declaration",
                            "module.interface");
    } else {
        declaration_alternative();
    }
    if (failed())
        return nullptr;
    return finish_node(SyntaxKind::ExportDeclaration, mark, first);
}

/*
 * [basic.link]/2 (the second alternative of translation-unit), with
 * [module.global.frag]:
 *
 *     global-module-fragment:
 *         module-keyword ; declaration-seq_opt
 *
 * and [module.private.frag]:
 *
 *     private-module-fragment:
 *         module-keyword : private ; declaration-seq_opt
 *
 * The declarations of the global module fragment end at the
 * module-declaration, those of the purview at module : private ;.
 */
NodeIndex Parser::module_unit_rest(bool global_fragment)
{
    if (global_fragment) {
        size_t mark = begin_node();
        TokenIndex first = position;
        add_token();
        add_token(); /* module ; */
        declaration_seq_until_module(false);
        finish_node(SyntaxKind::GlobalModuleFragment, mark, first);
        /* no module-declaration: the declarations run to the end */
        if (!at_module_declaration())
            return nullptr;
    }
    recover_declaration(&Parser::module_declaration);
    declaration_seq_until_module(true);
    if (at_private_module_fragment()) {
        size_t mark = begin_node();
        TokenIndex first = position;
        add_token();
        add_token();
        add_token();
        if (!accept(PreprocessingOpOrPunc::Semicolon))
            expected("';' after module : private", "module.private.frag");
        else
            declaration_seq_until_module(false);
        finish_node(SyntaxKind::PrivateModuleFragment, mark, first);
    }
    return nullptr;
}

/* declarations until the end, a module-declaration, or (with private_)
   a private-module-fragment */
void Parser::declaration_seq_until_module(bool private_)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    while (!at_end() && !at_module_declaration() &&
           !(private_ && at_private_module_fragment())) {
        declaration();
    }
    if (position != first)
        finish_node(SyntaxKind::DeclarationSeq, mark, first);
}

} // namespace cplusplus
