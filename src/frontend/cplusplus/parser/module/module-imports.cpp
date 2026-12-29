/*
 * module-imports.cpp: [module.import] the module files a translation unit
 * imports, found by the options of [impl.clang] (module-imports.h).
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string_view>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

static constexpr std::string_view file_option = "-fmodule-file=";
static constexpr std::string_view path_option = "-fprebuilt-module-path=";

void ModuleImports::configure(CheckedSpan<const char *const> given,
                              const char *relative_to, int standard)
{
    options = given;
    if (relative_to)
        directory = relative_to;
    edition = standard;
    units.append({.name = keep_text("")});
}

std::string_view ModuleImports::text_at(uint32_t at) const
{
    return {&texts[at]};
}

uint32_t ModuleImports::keep_text(std::string_view text)
{
    uint32_t at = texts.size();
    for (char c : text)
        texts.append(c);
    texts.append('\0');
    return at;
}

Optional<const ModuleImport &>
ModuleImports::import_at(uint32_t semicolon) const
{
    for (const ModuleImport &made : imports)
        if (made.semicolon == semicolon)
            return made;
    return none_value;
}

/* [module.private.frag]/1: what follows `module : private;` is not
   reachable from importing translation units */
static std::string_view importable_text(std::string_view text)
{
    static constexpr std::string_view keyword = "\n__preprocessed_module";
    for (size_t at = text.find(keyword); at != text.npos;
         at = text.find(keyword, at + 1)) {
        size_t next = text.find_first_not_of(' ', at + keyword.size());
        if (next != text.npos && text[next] == ':')
            return {text.data(), at + 1};
    }
    return text;
}

ImportOutcome ModuleImports::enter(pp::Context &p, std::string_view wanted,
                                   const char *path)
{
    std::array<char, 4096> joined;
    const char *from = path;
    if (*directory && !port::path_is_absolute(path)) {
        if (snprintf(joined.data(), joined.size(), "%s/%s", directory, path) >=
            static_cast<int>(joined.size()))
            return ImportOutcome::NoFile;
        from = joined.data();
    }
    size_t length = 0;
    common::AutoFree bytes =
        static_cast<char *>(port::file_read(port::CURRENT_DIR, from, &length));
    if (!bytes)
        return ImportOutcome::NoFile;
    auto file = module_file_read({bytes, length});
    if (!file)
        return ImportOutcome::NotModuleFile;
    if (file->name != wanted)
        return ImportOutcome::OtherModule;
    if (file->options.edition != edition)
        return ImportOutcome::OtherStandard;
    /* (known before its text is read: it may not import itself) */
    auto unit = static_cast<ModuleUnitNumber>(units.size());
    units.append({.name = keep_text(wanted), .importable = true});
    entered.append(unit);
    std::string_view text = importable_text(file->text);
    pp::module_text_enter(&p, path, text.data(), text.size());
    return ImportOutcome::Entered;
}

Optional<ImportOutcome> ModuleImports::refused(std::string_view wanted) const
{
    /* [module.import]/10: "A translation unit shall not have an interface
       dependency on itself." */
    if (units[own_module_unit].importable &&
        unit_name(own_module_unit) == wanted)
        return ImportOutcome::OwnInterface;
    for (ModuleUnitNumber unit : entered)
        if (unit_name(unit) == wanted)
            return ImportOutcome::OwnInterface;
    /* (a module-declaration imports its module, [module.unit]/8) */
    if (following == Following::Import && !units[current()].importable &&
        unit_name(current()) == wanted)
        return ImportOutcome::OwnModule;
    return none_value;
}

/* [module.import]/7: the module unit the declaration names, its text entered
   where it was not imported before */
ModuleImport ModuleImports::import(pp::Context &p, std::string_view wanted)
{
    ModuleImport made{.importer = current()};
    if (auto outcome = refused(wanted)) {
        made.outcome = *outcome;
        return made;
    }
    for (ModuleUnitNumber i = 1; i < units.size(); i++)
        if (unit_name(i) == wanted) {
            made.outcome = ImportOutcome::Again;
            made.unit = i;
            return made;
        }
    made.unit = static_cast<ModuleUnitNumber>(units.size());
    made.outcome = ImportOutcome::NotFound;
    /* [impl.clang]: the last option for a name is the one in effect, and
       comes before every directory */
    std::string_view named;
    for (const char *option : options) {
        std::string_view value = option;
        if (!value.starts_with(file_option))
            continue;
        value.remove_prefix(file_option.size());
        if (value.size() > wanted.size() && value.starts_with(wanted) &&
            value[wanted.size()] == '=')
            named = {value.data() + wanted.size() + 1,
                     value.size() - wanted.size() - 1};
    }
    if (named.data()) {
        /* (an argument's tail: it ends with the argument) */
        made.file = keep_text(named);
        made.outcome = enter(p, wanted, named.data());
        return made;
    }
    for (const char *option : options) {
        std::string_view value = option;
        if (!value.starts_with(path_option))
            continue;
        value.remove_prefix(path_option.size());
        /* [impl.clang]: M:part is in M-part.pcm */
        OwnedBuffer path;
        common::buffer_append(path.get(), value.data(), value.size());
        common::buffer_string_append(path.get(), "/");
        for (char c : wanted) {
            if (c == ':')
                c = '-';
            common::buffer_append(path.get(), &c, 1);
        }
        common::buffer_string_append(path.get(), ".pcm");
        ImportOutcome outcome = enter(p, wanted, path.data());
        if (outcome == ImportOutcome::NoFile)
            continue;
        made.file = keep_text({path.data(), path.size()});
        made.outcome = outcome;
        return made;
    }
    return made;
}

/* the ';' of a module- or import-declaration whose name is `name` */
void ModuleImports::declared(pp::Context &p, uint32_t semicolon)
{
    std::string_view written{name.data(), name.size()};
    OwnedBuffer whole;
    if (following == Following::Module) {
        /* `module;`, `module : private;` */
        if (written.empty() || written.starts_with(':'))
            return;
        units[current()] = {.name = keep_text(written),
                            .importable = exported || written.contains(':')};
        /* [module.unit]/8: "A module-declaration that contains neither an
           export-keyword nor a module-partition implicitly imports the
           primary module interface unit of the module as if by a
           module-import-declaration." */
        if (exported || written.contains(':'))
            return;
    } else if (written.starts_with(':')) {
        /* [module.import]/4: a partition of the unit's own module */
        std::string_view module = without_partition(unit_name(current()));
        common::buffer_append(whole.get(), module.data(), module.size());
    }
    common::buffer_append(whole.get(), written.data(), written.size());
    ModuleImport made = import(p, {whole.data(), whole.size()});
    made.semicolon = semicolon;
    imports.append(made);
}

void ModuleImports::follow(pp::Context &p, const pp::CxxToken &t,
                           uint32_t index, bool after_export)
{
    static_assert(std::string_view("__preprocessed_module").size() == 21);
    const pp::Ptok &token = t.token;
    std::string_view spelled{token.s, token.len};
    if (following == Following::Nothing) {
        pp::CxxDirectiveKeyword keyword = pp::cxx_directive_keyword(t);
        if (keyword == pp::CxxDirectiveKeyword::None)
            return;
        following = Following::Import;
        if (keyword == pp::CxxDirectiveKeyword::Module)
            following = Following::Module;
        exported = after_export;
        name.clear();
        return;
    }
    bool named = token.kind == lex::LexTokenIdentifier || spelled == "." ||
                 spelled == ":";
    if (named) {
        common::buffer_append(name.get(), spelled.data(), spelled.size());
        return;
    }
    /* (an attribute-specifier-seq comes between the name and the ';'; a
       header-name or anything else is no module's) */
    if (spelled == ";")
        declared(p, index);
    following = Following::Nothing;
}

void ModuleImports::leave(pp::Context &p)
{
    pp::module_text_leave(&p);
    entered.resize(entered.size() - 1);
}

} // namespace cplusplus

} // extern "C++"
