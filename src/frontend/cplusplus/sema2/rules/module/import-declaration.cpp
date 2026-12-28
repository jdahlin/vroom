/*
 * import-declaration.cpp: [module.import] Import declaration.
 *
 *     module-import-declaration:
 *         import-keyword module-name attribute-specifier-seq_opt ;
 *         import-keyword module-partition attribute-specifier-seq_opt ;
 *         import-keyword header-name attribute-specifier-seq_opt ;
 *
 * The parser has an imported unit's declarations as a translation-unit in the
 * declaration that imports it first; they are analysed there, in the same
 * regions, as another unit's (storage/module-units.h).
 */
module;

#include <array>
#include <bit>
#include <stdint.h>

module cplusplus;

import :internal;
import :rules_module;
import :rules_basic;
import :rules_declaration;

extern "C++" {

namespace cplusplus::sema2
{

/* the token of a module- or import-declaration its name begins at */
static SyntaxElement named_at(SyntaxElement written)
{
    TokenIndex at = written.first_token();
    if (ModuleDeclaration::accepts(written.kind()) &&
        syntax::is_interface(ModuleDeclaration(written)))
        at++;
    at++;
    return SyntaxElement::from_token(at);
}

void ModuleRules::import(SyntaxElement written, SyntaxElement unit, Name module)
{
    TokenIndex end = written.end_token();
    if (unit)
        end = unit.first_token();
    TokenIndex semicolon = TokenIndex{end.index() - 1};
    const ModuleImports &imports = context.module_imports();
    auto found = imports.import_at(semicolon.index());
    /* (a header-name's: no header is imported yet) */
    ImportOutcome outcome = ImportOutcome::NotFound;
    if (found)
        outcome = found->outcome;
    /* clang's fatal errors, after which nothing is analysed */
    const char *file = "";
    if (outcome == ImportOutcome::NoFile ||
        outcome == ImportOutcome::NotModuleFile ||
        outcome == ImportOutcome::OtherStandard)
        file = imports.file_name(found->file).data();
    switch (outcome) {
    case ImportOutcome::Entered:
        imported_unit(unit, found->unit);
        [[fallthrough]];
    case ImportOutcome::Again:
        context.import_module_unit(found->unit, context.exports());
        return;
    case ImportOutcome::NotFound:
        context.ill_formed(named_at(written), "module.import",
                           "module '{}' not found", module);
        break;
    case ImportOutcome::OwnInterface:
        context.ill_formed(written, "module.import",
                           "import of module '{}' appears within its own "
                           "interface",
                           module);
        break;
    case ImportOutcome::OwnModule:
        context.ill_formed(written, "module.import",
                           "import of module '{}' appears within its own "
                           "implementation",
                           module);
        break;
    case ImportOutcome::NoFile:
        context.ill_formed(written, "module.import",
                           "module file '{}' not found", file);
        break;
    case ImportOutcome::NotModuleFile:
        context.ill_formed(written, "module.import",
                           "file '{}' is not a valid module file", file);
        break;
    case ImportOutcome::OtherModule:
        context.ill_formed(SyntaxElement::from_token(semicolon),
                           "module.import",
                           "error in loading module '{}' from prebuilt "
                           "module path",
                           module);
        break;
    case ImportOutcome::OtherStandard:
        context.ill_formed(written, "module.import",
                           "precompiled file '{}' cannot be loaded due to a "
                           "configuration mismatch with the current "
                           "compilation",
                           file);
        break;
    }
    context.lose_module();
}

void ModuleRules::imported_unit(SyntaxElement unit, ModuleUnitNumber number)
{
    ImportedUnit inside(context, number, unit.first_token(), unit.end_token());
    analyse_module_unit(context, syntax::TranslationUnit(unit));
}

Optional<uint64_t> ModuleRules::repeatable(syntax::Declaration written)
{
    if (context.attaches_to_module() || written.is(SyntaxKind::UsingDirective))
        return none_value;
    /* its file, its region and its tokens: not its line and column, for what a
       macro makes is at the macro's name in one unit and spelled out in a
       module file's text (the copies in one unit are told apart by their
       order, ModuleUnits::repeated) */
    OwnedBuffer key;
    SourcePosition place = context.position(context.location(written));
    common::buffer_string_append(key.get(), place.file_name);
    common::buffer_append(key.get(), "", 1);
    auto region = std::bit_cast<std::array<char, sizeof(uint32_t)>>(
        context.scope().index().hashed());
    common::buffer_append(key.get(), region.data(), region.size());
    for (TokenIndex at = written.first_token(); at < written.end_token();
         at++) {
        context.spelling(SyntaxElement::from_token(at), key.get());
        common::buffer_append(key.get(), "", 1);
    }
    return common::digest_xxh3(key.data(), key.size());
}

/* [basic.def.odr]/13: "There can be more than one definition of a" class,
   inline function, template, ... "in a program provided that each definition
   appears in a different translation unit", and that "each such definition
   shall consist of the same sequence of tokens": the first unit's stands for
   them all */
Optional<uint32_t> ModuleRules::repeats(syntax::Declaration written)
{
    auto key = repeatable(written);
    if (!key)
        return none_value;
    ModuleUnits::Repeated made = context.repeated_declaration(*key);
    if (!made.before) {
        context.names_refused(written, {.redeclares = true});
        return made.entry;
    }
    /* (what it declared may have been declared before it, as a class it
       defines: found by name) */
    context.names_refused(written, {.redeclares = true});
    context.share_with_unit(made.first, made.end);
    uint32_t entry = repeated;
    return entry;
}

} // namespace cplusplus::sema2

} // extern "C++"
