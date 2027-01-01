/*
 * module-units.h: [module.import] the module units analysed in one
 * translation unit, which of them each declaration is of, and what each sees
 * of the others.  A translation unit that imports nothing has none of this but
 * one test (`filters`) on the way of a lookup.
 */
#pragma once

namespace cplusplus::sema
{

class ModuleUnits
{
  public:
    /* the declarations made from `next` on are of `unit`, which is where
       names are looked up from */
    void enter(ModuleUnitNumber unit, DeclarationIndex next);
    ModuleUnitNumber current() const
    {
        return looking;
    }
    /* the text from token `first` on is of `unit`, in the purview of a named
       module or not */
    void enter_text(uint32_t first, ModuleUnitNumber unit, bool attached);
    struct Text {
        uint32_t first;
        ModuleUnitNumber unit;
        bool attached;
    };
    Text text_at(uint32_t token) const;
    /* `importer` imports `unit`, whose own imports are known */
    void import(ModuleUnitNumber importer, ModuleUnitNumber unit,
                bool exported);
    /* the module a unit is of, without its partition (none: of no module,
       or not known yet); its purview has the declarations from `purview` on */
    void name(ModuleUnitNumber unit, Name module, DeclarationIndex purview);
    /* `declaration`, made in `unit`, is after its module-declaration */
    bool in_purview(ModuleUnitNumber unit, DeclarationIndex declaration) const;
    Optional<Name> module_of(ModuleUnitNumber unit) const;
    /* the unit a declaration was made in */
    ModuleUnitNumber unit_of(DeclarationIndex declaration) const;
    /* `unit` declares it as well, and exports it */
    void share(DeclarationIndex declaration, ModuleUnitNumber unit,
               bool exported);
    /* a unit that `from` imports declares it as well, where `from` sees it */
    bool is_shared_with_importer(DeclarationIndex declaration,
                                 ModuleUnitNumber from) const;
    bool is_shared(DeclarationIndex declaration, ModuleUnitNumber unit) const;
    /* how the names of `of` are seen from `from` */
    enum class Sight : uint8_t {
        None,
        Exported,   /* the exported ones */
        SameModule, /* ... and the others of its purview */
    };
    Sight sight(ModuleUnitNumber from, ModuleUnitNumber of) const;
    /* the units whose own import-declarations or module-declaration
       `importer` has, in order, and nothing after the last */
    Optional<ModuleUnitNumber> direct_import(ModuleUnitNumber importer,
                                             uint32_t &next) const;
    /* a declaration the units may have in common, by a digest of its place
       and tokens: what it declared where the first had it; `before`: that was
       another unit than the current one, which has it now */
    struct Repeated {
        uint32_t entry = 0;
        DeclarationIndex first, end;
        bool before = false;
    };
    Repeated repeated(uint64_t digest);
    /* OPTIMIZATION: such a declaration's place and tokens.  Those of a file
       (a digest of its name) that one unit alone has had need no digest: they
       wait for another unit to come to that file */
    struct Written {
        uint64_t file = 0;
        uint32_t region = 0;
        TokenIndex first{}, end{};
    };
    /* the entry of `written`, the current unit's, when only it has had the
       file; else none, and first_waiting is to be digested until none waits */
    Optional<uint32_t> alone_in_file(const Written &written);
    Optional<uint32_t> first_waiting(uint64_t file);
    Written waiting(uint32_t entry) const
    {
        return commons[entry].written;
    }
    void digested(uint32_t entry, uint64_t digest);
    void repeated_declares(uint32_t entry, DeclarationIndex first,
                           DeclarationIndex end);
    /* [module.import]/3: more than one unit is analysed */
    bool several = false;
    /* ... and a lookup finds what the current one sees */
    bool filters = false;
    /* [impl.clang]: the functions of builtins, which every unit sees
       (parser/builtin-definitions.cpp); of a run of leading declarations and
       of the unit each */
    void builtins_declared(DeclarationIndex first, DeclarationIndex end)
    {
        builtins.append({.first = first, .end = end});
    }
    bool is_builtin(DeclarationIndex declaration) const
    {
        for (const Builtins &of : builtins)
            if (!declaration.precedes(of.first) && declaration.precedes(of.end))
                return true;
        return false;
    }

  private:
    struct Builtins {
        DeclarationIndex first, end;
    };
    OwnedArray<Builtins> builtins;
    struct Run {
        DeclarationIndex first;
        ModuleUnitNumber unit = own_module_unit;
    };
    struct Import {
        ModuleUnitNumber importer, unit;
        bool exported;
        bool direct;
    };
    struct SharedKey {
        DeclarationIndex declaration;
        ModuleUnitNumber unit = 0;
        friend constexpr bool operator==(SharedKey, SharedKey) = default;
        constexpr uint64_t hashed() const
        {
            return uint64_t{declaration.hashed()} << 32 | unit;
        }
    };
    /* the import of `unit` by `importer`, its own or through another's */
    Optional<uint32_t> imported(ModuleUnitNumber importer,
                                ModuleUnitNumber unit) const;
    void add(Import made);
    bool same_module(ModuleUnitNumber a, ModuleUnitNumber b) const;

    OwnedArray<Text> texts;
    struct Common {
        DeclarationIndex first, end;
        /* the next of the same digest: the same place and tokens again in
           one unit */
        Optional<uint32_t> next;
        Written written;
        /* the next that waits in its file */
        Optional<uint32_t> next_waiting;
    };
    OwnedArray<Common> commons;
    struct FileDeclarations {
        ModuleUnitNumber unit = own_module_unit;
        bool several = false;
        Optional<uint32_t> first_waiting, last_waiting;
    };
    unordered_map<uint64_t, FileDeclarations> files;
    unordered_map<uint64_t, uint32_t> common_first;
    /* the units that have each */
    struct CommonKey {
        uint32_t entry = 0;
        ModuleUnitNumber unit = 0;
        friend constexpr bool operator==(CommonKey, CommonKey) = default;
        constexpr uint64_t hashed() const
        {
            return uint64_t{entry} << 32 | unit;
        }
    };
    unordered_map<CommonKey, bool> had;
    ModuleUnitNumber looking = own_module_unit;
    /* in the order of the declarations */
    OwnedArray<Run> runs;
    OwnedArray<Import> imports;
    OwnedArray<Optional<Name>> modules;
    OwnedArray<Optional<DeclarationIndex>> purviews;
    unordered_map<SharedKey, bool> shared;
    /* the units that declare it as well in their purviews, a list each */
    struct PurviewShare {
        ModuleUnitNumber unit = own_module_unit;
        bool exported = false;
        Optional<uint32_t> next;
    };
    OwnedArray<PurviewShare> purview_shares;
    unordered_map<DeclarationIndex, uint32_t> purview_shared;
};

} // namespace cplusplus::sema
