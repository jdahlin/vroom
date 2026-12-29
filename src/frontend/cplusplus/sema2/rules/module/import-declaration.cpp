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
#include <string.h>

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

bool ModuleRules::ahead(SyntaxElement written)
{
    SyntaxElement unit;
    if (ModuleDeclaration::accepts(written.kind()))
        unit = ModuleDeclaration(written).imported_unit();
    else if (ModuleImportDeclaration::accepts(written.kind()))
        unit = ModuleImportDeclaration(written).imported_unit();
    else
        return false;
    TokenIndex end = written.end_token();
    if (unit)
        end = unit.first_token();
    auto found = context.module_imports().import_at(end.index() - 1);
    /* (a partition's module-declaration imports nothing) */
    if (!found)
        return ModuleDeclaration::accepts(written.kind());
    if (found->outcome == ImportOutcome::Entered)
        imported_unit(unit, found->unit);
    return found->outcome == ImportOutcome::Entered ||
           found->outcome == ImportOutcome::Again;
}

void ModuleRules::imported_unit(SyntaxElement unit, ModuleUnitNumber number)
{
    ImportedUnit inside(context, number, unit.first_token(), unit.end_token());
    analyse_module_unit(context, syntax::TranslationUnit(unit));
}

/* its file, its region and its tokens: not its line and column, for what a
   macro makes is at the macro's name in one unit and spelled out in a module
   file's text (the copies in one unit are told apart by their order,
   ModuleUnits::repeated) */
uint64_t ModuleRules::digest(const ModuleUnits::Written &written)
{
    OwnedBuffer key;
    auto place = std::bit_cast<std::array<char, sizeof(uint64_t) * 2>>(
        std::array<uint64_t, 2>{written.file, written.region});
    common::buffer_append(key.get(), place.data(), place.size());
    for (TokenIndex at = written.first; at < written.end; at++) {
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
    if (context.attaches_to_module() || written.is(SyntaxKind::UsingDirective))
        return none_value;
    const char *file = context.position(context.location(written)).file_name;
    ModuleUnits::Written place{.file = common::digest_xxh3(file, strlen(file)),
                               .region = context.scope().index().hashed(),
                               .first = written.first_token(),
                               .end = written.end_token()};
    ModuleUnits &units = context.common_declarations();
    if (auto entry = units.alone_in_file(place)) {
        context.names_refused(written, {.redeclares = true});
        return entry;
    }
    while (auto entry = units.first_waiting(place.file))
        units.digested(*entry, digest(units.waiting(*entry)));
    ModuleUnits::Repeated made = units.repeated(digest(place));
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
