#ifndef VCC_FRONTEND_CPLUSPLUS_MODULE_IMPORTS_H
#define VCC_FRONTEND_CPLUSPLUS_MODULE_IMPORTS_H
/*
 * module-imports.h: [module.import] the module units a translation unit
 * imports.  The token stream follows the module- and import-declarations as
 * their tokens come; at the ';' of an import whose module file is found, and
 * that no import named before, the unit's own tokens come next, ended by an
 * end-of-file token, and then those after the ';'.
 */
#include "common/span.h"
#include "frontend/cplusplus/optional.h"
#include "frontend/cplusplus/owned.h"
#include "frontend/pp/cxx.h"

#include <cstdint>
#include <string_view>

namespace cplusplus
{

/* where the command says that module files are */
struct ModuleSource {
    std::string_view name; /* empty: `path` is a directory, of M.pcm for M */
    const char *path;
};

/* a unit's number: the translation unit itself is 0, the imported ones
   follow in the order their text is entered */
using ModuleUnitNumber = uint32_t;
inline constexpr ModuleUnitNumber own_module_unit = 0;

enum class ImportOutcome : uint8_t {
    Entered,  /* the unit's tokens come after the ';' */
    Again,    /* imported before */
    NotFound, /* no option names a file, and no directory has it */
    NoFile,   /* the file an option names cannot be read */
    NotModuleFile,
    OtherModule,   /* the file is another module's */
    OtherStandard, /* made with another -std= */
    OwnInterface,  /* the unit depends on its own interface */
    OwnModule,     /* an implementation unit names its module */
};

struct ModuleImport {
    uint32_t semicolon; /* the token's index */
    ImportOutcome outcome;
    ModuleUnitNumber unit; /* of Entered and Again */
    ModuleUnitNumber importer;
    uint32_t file; /* file_name()'s, where the outcome names one */
};

/* [module.unit]: the module-name of a unit's name `M` or `M:P` */
inline std::string_view without_partition(std::string_view name)
{
    size_t colon = name.find(':');
    if (colon != std::string_view::npos)
        name.remove_suffix(name.size() - colon);
    return name;
}

class ModuleImports
{
  public:
    /* `given`, in the command's order, outlives this */
    void configure(common::VspanRange<const ModuleSource> given,
                   const char *relative_to, int standard);
    /* whether `t` is of a module- or import-declaration, whose keyword phase 4
       spells as nothing else is (OPTIMIZATION: asked of every token) */
    bool follows(const pp::CxxToken &t) const
    {
        return following != Following::Nothing || t.token.len == 21;
    }
    /* whether the next one is, whatever it is */
    bool in_declaration() const
    {
        return following != Following::Nothing;
    }
    /* such a token of the source, the `index`th, `after_export` the keyword;
       what comes next may be a module unit's text */
    void follow(pp::Context &p, const pp::CxxToken &t, uint32_t index,
                bool after_export);
    /* whether an end-of-file token ends an imported unit */
    bool in_imported_unit() const
    {
        return !entered.empty();
    }
    /* ... and goes back to the unit that imports it */
    void leave(pp::Context &p);

    Optional<const ModuleImport &> import_at(uint32_t semicolon) const;
    /* a file's path as the options give it */
    std::string_view file_name(uint32_t file) const
    {
        return text_at(file);
    }
    /* the translation unit's own and the imported ones */
    uint32_t unit_count() const
    {
        return units.size();
    }
    std::string_view unit_name(ModuleUnitNumber unit) const
    {
        return text_at(units[unit].name);
    }

  private:
    struct Unit {
        uint32_t name; /* with its partition */
        /* others can import it: an interface unit or a partition */
        bool importable;
    };
    enum class Following : uint8_t { Nothing, Module, Import };

    std::string_view text_at(uint32_t at) const;
    uint32_t keep_text(std::string_view text);
    void declared(pp::Context &p, uint32_t semicolon);
    /* whether `wanted` may not be imported here, and why */
    Optional<ImportOutcome> refused(std::string_view wanted) const;
    ModuleImport import(pp::Context &p, std::string_view wanted);
    ImportOutcome enter(pp::Context &p, std::string_view wanted,
                        const char *path);
    ModuleUnitNumber current() const
    {
        if (entered.empty())
            return own_module_unit;
        return entered.back();
    }

    common::VspanRange<const ModuleSource> sources;
    const char *directory = ""; /* empty: the process's */
    int edition = 0;
    /* NUL-terminated strings, each named by where it starts */
    OwnedArray<char> texts;
    OwnedArray<Unit> units;
    OwnedArray<ModuleUnitNumber> entered;
    OwnedArray<ModuleImport> imports;
    /* the declaration being followed, and its name so far */
    Following following = Following::Nothing;
    bool exported = false;
    OwnedBuffer name;
};

} // namespace cplusplus

#endif
