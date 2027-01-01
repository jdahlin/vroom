/*
 * unit.h: a crate being compiled, and with it core (prelude.cpp): their
 * source texts, modules, names, items and diagnostics.  A Location counts
 * through all the texts, one after another.
 */
#ifndef VCC_FRONTEND_RUST_UNIT_H
#define VCC_FRONTEND_RUST_UNIT_H

#include "lints.h"
#include "stability.h"
#include "syntax.h"

namespace rust
{

struct SourceText {
    const char *path = nullptr;
    const char *text = nullptr;    /* followed by a NUL */
    const Module *crate = nullptr; /* its root; null: none's */
    uint32_t length = 0;
    /* the Location of its first byte */
    uint32_t base = 0;
    /* which file it is, whatever path led to it; 0: none */
    uint64_t device = 0, file = 0;
    /* ... and what it was like (library-image.h) */
    int64_t size = 0;
    timespec modified{};
    void note_file(const char *at);
    /* it is still that */
    bool is_as_noted(const char *directory) const;
    /* where its lines begin, once a place in it was asked for */
    List<uint32_t> lines;
};

/* reference.names.namespaces */
enum class Namespace : uint8_t { Type, Value };

/* a!(), #[a], #[derive(a)] */
enum class MacroUse : uint8_t { Call, Attribute, Derive };

struct Definitions;
struct Import;
struct MacroProgram;

/* what a name is outside the item that it is in */
enum class OuterName : uint8_t { None, Generic, Self };

/* how a module has one of its names */
struct Binding {
    Visibility visibility;
    /* the `use` it comes from; null: an item of the module */
    const Import *by = nullptr;
    const Definitions *from = nullptr; /* ... of what */
    /* two `use m::*` have different ones */
    bool is_ambiguous = false;
    const Import *second = nullptr; /* ... the later of them */
    /* ... which was not always seen: a lint */
    bool was_accepted = false;
    /* an item of the module, where a `*` has another one */
    bool hides_glob = false;
};

/* what a name is in a module, in each namespace */
struct Definitions {
    Name name;
    Module *module = nullptr;
    Definitions *next_in_module = nullptr;

    Adt *adt = nullptr;
    Alias *alias = nullptr;
    Trait *trait = nullptr;
    Module *submodule = nullptr;
    Variant *struct_variant = nullptr; /* V in `V { }`, as it is for V(x) */
    Binding type;

    /* (its visibility is not looked at) */
    const MacroRules *macro = nullptr;

    Function *function = nullptr;
    Constant *constant = nullptr;
    Variant *variant = nullptr;
    /* a unit or tuple struct, as the value or function that makes it */
    Adt *constructor = nullptr;
    Binding value;

    bool has(Namespace n) const
    {
        if (n == Namespace::Type)
            return adt || alias || trait || submodule || struct_variant;
        return function || constant || variant || constructor;
    }
    Binding &binding(Namespace n)
    {
        if (n == Namespace::Type)
            return type;
        return value;
    }
    const Binding &binding(Namespace n) const
    {
        if (n == Namespace::Type)
            return type;
        return value;
    }
};

/* reference.items.use: `use path as name` or `use path::*` */
struct Import {
    Location at, name_at;
    Module *in = nullptr;
    Path *path = nullptr;
    Name name; /* none: `as _` */
    Visibility visibility;
    bool all = false;
    /* m::{self}: only the module */
    bool type_only = false;
    bool is_resolved = false;
    /* (unused-imports.cpp) a name is found by it; another crate may use it */
    mutable bool is_used = false, is_exposed = false;
    /* no namespace could be given on as widely as asked */
    bool is_narrowed = false;
    bool is_refused = false; /* it names nothing */
    uint32_t inside = 0;     /* Unit::nestings */
    Definitions *made = nullptr;
    Import *next_in_module = nullptr;
};

/* what the first `next` segments of a path name; found null: segment `next`
   is not in the module `in`, or, `next` past the last, the path is `in` */
/* an import as it is written, or an empty {}, from its first token to where its
   last one ends */
struct UseTree {
    Location at, end, word; /* its `use` */
    uint32_t statement = 0; /* which `use` it is of */
    const Import *import = nullptr;
    /* the path before `*` or `{}`, if no import has it as it is written */
    const Path *path = nullptr;
};

/* the first name of a path to what is built in: #[derive(fmt::Debug)] */
struct NamedInPassing {
    const Module *scope = nullptr;
    Name name;
};

/* extern crate name; */
struct ExternCrate {
    const Import *import = nullptr;
    bool has_macros = false; /* #[macro_use] */
};

struct Resolved {
    const Definitions *found = nullptr;
    Module *in = nullptr;
    uint32_t next = 0;
};

/* the types whose variances are being found, one by another */
struct VaryingAdts {
    bool is_running = false, changes = false;
    uint32_t round = 0;
    OwnedArray<Adt *> visited;
};

struct NameEntry {
    const char *text = nullptr;
    uint32_t length = 0;
    /* the methods and associated functions of the name (Function::same_name) */
    Function *first_method = nullptr;
    Constant *first_constant = nullptr; /* Constant::same_name */
    /* a function of the name has a Function::constant_arguments */
    bool may_take_constant = false;
    /* the macros of the name (MacroRules::same_name), and whether one of them
       writes items (late-bodies.cpp), if that is known */
    const MacroRules *last_macro = nullptr;
    std::optional<bool> writes_items;
    std::optional<bool> writes_outside; /* ... that matter outside of a body */
    bool is_crate = false;              /* of --extern */
};

/* a macro's call, and in what it became the tokens that expansion `outside`
   had written into the macro */
struct Expansion {
    const MacroRules *macro = nullptr;
    uint32_t outside = 0;
    Location call;
    /* its names are looked up where the macro is written: a `macro`'s, and a
       program's of Span::def_site() */
    bool is_opaque = false;
    /* ... where the call is: a program's of Span::call_site() */
    bool is_transparent = false;
};

/* a macro called by its name alone, or by a path, looked at again when all is
   read (ambiguous.cpp) */
struct MacroCall {
    const Path *path = nullptr;
    const MacroRules *textual = nullptr;
    uint32_t inside = 0;
};

/* #[define_opaque(A)]: the function or constant whose body says which type a
   `type A = impl B` is */
struct Definer {
    Function *function = nullptr;
    Constant *constant = nullptr;
    List<Path *> aliases;
    bool is_refused = false; /* it says of one nothing */
};

/* #[lang = "add"], #[rustc_diagnostic_item = "debug_trait"]: how core says
   which of its items the language means */
struct MacroFunction { /* reference.procedural-macros */
    MacroUse use = MacroUse::Call;
    Name name; /* the function's, or the trait's that a derive is for */
    List<Name> helpers; /* #[proc_macro_derive(A, attributes(b, c))] */
    const Function *function = nullptr;
    List<Name> allowed; /* #[allow_internal_unstable(a, b)] */
};

struct LangItem {
    Name name;
    Trait *trait = nullptr;
    Adt *adt = nullptr;
    Function *function = nullptr;
};

struct Place {
    const SourceText *source = nullptr;
    uint32_t line = 0, column = 0;
};

/* the file, where a relative path is of the directory (null: the process's);
   false: errno has why */
bool file_mapped(const char *directory, const char *path,
                 port::FileMapping &file);

class MacroAnswers;

/* which body it is of those that macros made of the same text.  They are counted
   as the crate's items are read, so it is the same whatever body is read first */
struct BodyPlace {
    uint64_t inside = 0; /* in this process */
    uint64_t number = 0; /* for the symbols of all; 0: it is the only one */
};

class Unit
{
  public:
    Unit() = default;
    Unit(const Unit &) = delete;
    Unit &operator=(const Unit &) = delete;

    Pool pool;
    /* while a macro's rule is matched, what is outside: the trees of its
       fragments, which only say where they end, are in `pool` (MatchPool) */
    Pool outside;
    bool is_matching = false;
    Pool &lasting()
    {
        if (is_matching)
            return outside;
        return pool;
    }
    /* what the tokens of the crate that is read are in, which are given back
       when it has been.  What is needed of them then is kept (parse_crate) */
    Pool *texts = nullptr;
    List<Token> text(const OwnedArray<Token> &tokens)
    {
        if (texts && !is_matching)
            return texts->list(tokens);
        return pool.list(tokens);
    }
    List<Token> kept(const List<Token> &tokens)
    {
        if (texts)
            return pool.list(tokens.items, tokens.count);
        return tokens;
    }
    /* by their bases */
    OwnedArray<SourceText> sources;
    /* tokens_of's, kept from one text to the next: it grows to the largest */
    OwnedArray<Token> read_tokens;
    /* the crate's root file among them; before it the library's, then from
       first_source those of the crates --extern names.  0: not read yet */
    uint32_t main_source = 0, first_source = 0;
    /* the library's crates that were read once the program's named them */
    struct Places {
        uint32_t first = 0, last = 0;
    };
    OwnedArray<Places> late_crates;
    /* what relative paths are read from; null: the process's */
    const char *directory = nullptr;
    /* what cfg() asks of the target */
    int target = 0; /* pp::PpLinuxX8664, ... */
    /* what the crates' functions check, each once: the program's own, which the
       library has too, are the first */
    OwnedArray<Checks> checks;
    const Checks &checks_of(const Module &in) const
    {
        return checks[in.root()->checks];
    }
    /* the name of a file where the program has it (file!(), a panic) and in a
       message: --remap-path-prefix */
    const char *path_in_program(const SourceText &of);
    const char *path_in_message(const SourceText &of);
    /* a macro has an `attr` or `derive` rule */
    bool has_attribute_macros = false;
    bool has_implementables = false;
    OwnedArray<MacroProgram *> macro_programs; /* (macro-server.h) */
    OwnedArray<SourceText> program_files;      /* ... which files they are */
    MacroAnswers *answers = nullptr;           /* ... or have run, or null */
    DebugFormat debug_format = DebugFormat::Full;
    bool is_msvc = false;
    /* the library is 1.101's, not 1.49's or the stand-in */
    bool has_newer_library = false;
    /* StandardLibrary: the object has the library's functions, not a crate's */
    MadePart made_part = MadePart::Program;
    /* what the root crate uses of others is checked with it and made in its
       object; false: it is only named */
    bool follows_crates = true;
    /* the crates of --extern that are read from their sources */
    OwnedArray<Module *> source_crates;
    /* --sysroot gives one; else core is prelude.cpp's own */
    bool has_library = false;
    VaryingAdts varying;
    /* a panic runs the destructors on its way: with std's own files */
    bool unwinds = false;
    /* where the library's files are; null: there are none */
    const char *library_directory = nullptr;
    std::string_view library_lock;          /* its Cargo.lock */
    bool has_standard_files = false;        /* std's own, not the stand-in */
    bool has_portable_simd = false;         /* core::simd has been read */
    Constant *allocator = nullptr;          /* #[global_allocator] */
    Function *panic_handler = nullptr;      /* #[panic_handler] */
    Function *allocation_handler = nullptr; /* #[alloc_error_handler] */
    Function *main = nullptr; /* #[rustc_main]; null: the one of the name */
    const common::MessageSink *messages = nullptr; /* CompileOptions' */
    int errfd = 2;
    uint32_t errors = 0;
    /* there is no syntax tree of all that is written */
    bool is_cut = false;
    bool has_conflict = false;               /* Parser::refuse_conflict() */
    const Token *without_conflict = nullptr; /* the text it looked at last */
    /* where paths have names of imports that were refused: hush_unimported() */
    OwnedArray<Location> unimported;
    OwnedArray<const Import *> refused_imports;
    /* nothing more is said: Program::refuse_endless() */
    bool is_over = false;

    OwnedArray<Function *> functions;
    OwnedArray<Adt *> adts;
    OwnedArray<Constant *> constants;
    OwnedArray<Impl *> impls;
    OwnedArray<Impl *> refusals;    /* impl !A for B */
    OwnedArray<Impl *> typed_impls; /* without a trait, with types */
    OwnedArray<Trait *> traits;
    OwnedArray<Alias *> aliases;
    OwnedArray<Module *> modules;
    OwnedArray<Import *> imports;
    OwnedArray<UseTree> use_trees;
    /* how many of them have been collected (collect_items) */
    struct Named {
        uint32_t modules = 0, adts = 0, aliases = 0, traits = 0, functions = 0,
                 constants = 0, imports = 0, impls = 0, refusals = 0;
    };
    Named named;
    uint32_t uses = 0; /* how many `use`s were read */
    OwnedArray<NamedInPassing> named_in_passing;
    /* the crate's macros, and the rules of them that a call came to */
    OwnedArray<const MacroRules *> own_macros;
    OwnedArray<const MacroRule *> used_rules;
    /* those of a crate of procedural macros */
    OwnedArray<MacroFunction> macro_functions;
    /* #[eii] (parse-implementable.cpp) */
    OwnedArray<Implementable *> implementables;
    OwnedArray<Function *> delegated;                 /* `reuse a::b;` */
    OwnedArray<const GlobDelegation *> delegates_all; /* `reuse A::*;` */
    OwnedArray<Implementation> implementations;
    void add(Module *m);
    void add(Import *i);
    OwnedArray<LangItem> lang_items;
    Trait *lang_trait(Name name) const;
    OwnedArray<Definer> definers;
    /* ---- features (gates.cpp) ---- */
    /* a use of what the crate has to ask for with #![feature] */
    struct Gated {
        const Module *crate = nullptr;
        Location at;
        std::string_view feature, what;
        const char *code = "E0658";
        bool is_of_item = false; /* not of one that #[cfg] leaves out */
    };
    OwnedArray<Gated> gated;
    /* what is at `at`, in a file of `in`, asks for the feature */
    void gate(const Module &in, Location at, std::string_view feature,
              std::string_view what);
    /* ... once the crate is read: the error, if it has not */
    OwnedArray<Location> forced_keywords; /* k#fn */
    void require_feature(const Module &in, Location at,
                         std::string_view feature, std::string_view what);
    bool has_feature(const Module &crate, std::string_view feature) const;
    std::string_view joined(std::string_view before, std::string_view name,
                            std::string_view after);
    void report_gates();
    /* ... without what is wrong since there were `first` */
    void drop_refusals(uint32_t first);
    /* ---- what is not stable (stability.cpp) ---- */
    OwnedArray<StableRange> stable_ranges;
    OwnedArray<DeprecatedRange> deprecated_ranges;
    /* the lint deprecated: `use` names the item at `at` */
    void check_deprecated(Location use, Location at);
    const DeprecatedRange *deprecated_at(Location at) const;
    std::string_view written(Name name) const
    {
        return {text_of(name), static_cast<size_t>(length_of(name))};
    }
    bool is_withheld(const Module &user, Location at, const Module &in);
    /* ... is an error at `use` */
    void require_stable(const Module &user, Location use, Location at,
                        const Module &in);
    /* ... of the program's crate */
    void require_stable(Location use, Location at, const Module &in)
    {
        if (!is_of_library(use))
            require_stable(*root, use, at, in);
    }
    void require_stable(const Module &user, Location use, const MacroRules &m);
    void check_stable(const Path &path, const Resolved &r, Namespace n);
    /* ---- lints (lints.cpp) ---- */
    OwnedArray<LintRange> lint_ranges;
    OwnedArray<CommandLevel> command_levels;
    LintLevel highest_level = LintLevel::Forbid; /* --cap-lints */
    List<MacroRules> built_in_macros;
    bool has_whole_items = false; /* a macro has matched an item or statement */
    bool has_levels = false;      /* one is there, or is being read */
    OwnedArray<FoundLint> found_lints;
    OwnedArray<ExternCrate> extern_crates;
    OwnedArray<UnstableLint> unstable_lints;
    VFORMAT(4, 5)
    void lint(Lint lint, Location at, const char *format, ...);
    /* what a procedural macro says */
    void warn(Location at, std::string_view message);
    /* an error that is at no place in a source */
    void say(const char *format, ...) VFORMAT(2, 3);
    bool may_deny(Lint lint) const;
    LintLevel level_of(Lint lint, Location at) const;
    /* one of the library's that is read after others */
    bool is_of_late_crate(uint32_t at) const;
    bool is_of_library(Location at) const;
    /* what is from here on the compiler wrote; 0: nothing */
    uint32_t own_source_end = 0;
    /* once all is checked: those that are errors here */
    void report_lints();
    void check_forbidden();
    bool is_changed_before(const LintRange &r) const;
    /* some crate is #![no_core]: it writes what the library has */
    bool has_own_core = false;
    bool has_opaque_items = false; /* an impl's `type A = impl B` */

    /* the crate; core, alloc and std, the last two null without core's files;
       the library's items in core (prelude.cpp); what every module has
       without a `use`; the crates' names, and those that the library sees */
    Module *root = nullptr, *core = nullptr, *alloc = nullptr,
           *standard = nullptr, *library = nullptr, *std_prelude = nullptr,
           *externs = nullptr, *library_externs = nullptr;
    /* the crate called so where scope is, or null */
    const Definitions *crate_named(const Module *scope, Name name) const;
    void note_crate(Module *scope, Name name);
    /* ... and the impls from first_impl on without those of the others */
    void find_loaded_crates(uint32_t first_impl);
    List<Module *> crates_known_to(Module *crate);
    static bool knows_crate(const Module &crate, const Module &other);
    void write_crate(const Module &of, OwnedArray<char> &out) const;
    /* ... whatever `extern crate a as b;` says */
    const Definitions *extern_named(const Module *scope, Name name) const;
    /* of a block with items, for their symbols.  The library's follows from its
       place alone: it is the same whatever is read before it */
    uint64_t block_number(const Module &block, const BodyPlace &in);
    uint32_t blocks_numbered = 0;
    /* a body that begins at `at`, in the body `outer` */
    BodyPlace place_body(const BodyPlace &outer, Location at);
    uint64_t number_of_place(uint64_t number, Location at) const;
    OwnedMap<uint64_t, uint32_t> bodies_at;
    OwnedSet<uint64_t> library_blocks;
    /* the first is no expansion */
    OwnedArray<Expansion> expansions;
    uint32_t tokens_expanded = 0;
    /* the calls of macros, each with the call whose text it is in: 0 is no
       call.  (An expansion is of one token, and here it is where that is) */
    OwnedArray<uint32_t> nestings;
    OwnedArray<MacroCall> macro_calls;
    /* #![no_main] */
    bool no_main = false;
    bool is_library = false;
    bool is_macros = false; /* --crate-type=proc-macro (macro-program.h) */
    bool is_test = false;   /* --test */
    Location ends;          /* behind its root file's last token */
    /* #![test_runner(path)], which is given all that is #[test_case], and
       #![reexport_test_harness_main = "name"], what runs them */
    const Path *test_runner = nullptr;
    Name test_main;
    struct TestItem {
        const Module *module = nullptr;
        Name name;
    };
    OwnedArray<TestItem> test_items;
    /* what is written from here on is ours, and may name what is private */
    uint32_t made_from = UINT32_MAX;
    /* an object is made of it: rustc says of some errors that they are only
       those of a build, not of `cargo check` */
    bool is_built = false;

    Name intern(const char *text, uint32_t length);
    Name intern(const char *text);
    Name intern(std::string_view text)
    {
        return intern(text.data(), static_cast<uint32_t>(text.size()));
    }
    /* a string literal's bytes */
    static std::string_view string_of(const Token &t);
    std::string_view architecture() const;
    void add_macro(MacroRules *m);
    NameEntry &entry(Name name)
    {
        return names[name.id];
    }
    /* for "%.*s" */
    int length_of(Name name) const
    {
        return static_cast<int>(names[name.id].length);
    }
    const char *text_of(Name name) const
    {
        return names[name.id].text;
    }
    /* (inline, so that a literal's length is known: an attribute's name is
       compared with dozens) */
    [[gnu::always_inline]] bool is_named(Name name, const char *text) const
    {
        const NameEntry &entry = names[name.id];
        return entry.length == strlen(text) &&
               !memcmp(entry.text, text, entry.length);
    }

    /* text added to the sources: its number.  The bytes are the caller's */
    uint32_t add_source(const char *path, const char *text, size_t length);
    /* the file added to the sources; false: it cannot be read (errno) */
    /* is_raw: with its \r\n, which are \n in a program
       (reference.input.crlf) */
    bool load(const char *path, uint32_t &source, bool is_raw = false);
    bool is_readable(const char *path) const;
    /* a path as the host writes them: `text` may not end in a zero */
    static bool is_absolute(std::string_view text);
    /* how much of it is the directory, with its last separator */
    static size_t directory_length(const char *path);
    bool is_in_core(Location at) const
    {
        return !first_source || at.at < sources[first_source].base;
    }
    Place place_of(Location at);
    const SourceText *place_of_source(Location at) const;
    /* a token as it is written */
    std::string_view text_at(const Token &token) const;
    /* that of the crate which wrote what is at `at`, in a file of `in`: a
       macro's text is of the macro's crate */
    /* the expansion whose names those of `expansion` are; 0: the source's */
    uint32_t site(uint32_t expansion) const;
    uint32_t edition_at(Location at, const Module &in) const;
    /* the call in the crate's own text that led to what is at `at` */
    Location outermost_call(Location at) const;

    /* ---- names (names.cpp) ---- */
    /* m's entry for the name, or null */
    Definitions *definitions(const Module *m, Name name) const;
    /* ... made if there is none; for no name, another one each time */
    Definitions *define(Module *m, Name name);
    /* what a name means where it is written: a block's, the module's, a
       crate, the standard prelude's */
    /* ... of the crates and the prelude */
    const Definitions *look_up_outside(const Module *scope, Name name,
                                       Namespace n) const;
    const Definitions *look_up(const Module *scope, Name name,
                               Namespace n) const;
    /* the path's first `segments` segments, the last in namespace n;
       reports: what it may not name */
    Resolved resolve(const Path &path, uint32_t segments, Namespace n,
                     bool reports);
    void hush_unimported(const Path &path, const Module *in, Name name,
                         bool walks);
    /* the trait a path names, or null, not reported */
    Trait *trait_of_path(const Path &path);
    void refuse_trait(const Path &path, const List<Generic> &generics);
    /* "struct" and the like: what a type's path names, or null */
    const char *type_kind(const Path &path);
    /* (outer-names.cpp) */
    bool names_outer_local(const Path &path, const Function *from) const;
    static Impl *impl_around(const Path &path);
    OuterName outer_generic(const Path &path) const;
    bool refuse_outer_generic(const Path &path);
    void refuse_ambiguous(const PathSegment &s, const Binding &binding,
                          bool is_other);
    /* where Self: Sized, of the parameter of that name */
    bool asks_size(const Generics &of, Name name);
    bool gives_size(const Trait *t, uint32_t depth);
    /* whether a method of t can be called from scope by its name */
    bool is_trait_in_scope(const Module *scope, const Trait &t);
    /* the `use`s by which d or t is known are not for nothing
       (unused-imports.cpp) */
    void use_imports(const Definitions &d, Namespace n) const;
    void check_rooted(const Path &p); /* editions.cpp */
    void use_trait(const Module *scope, const Trait &t);
    bool stands_for(const Trait *t, const Trait &wanted);
    /* i32, bool, str, ... */
    bool is_primitive(Name name) const;

    /* one error at `at`; code: rustc's number of it ("E0308"), or null */
    VFORMAT(4, 5)
    void error(Location at, const char *code, const char *format, ...);
    /* while it is not 0, errors are not reported: what is looked at was
       looked at before */
    uint32_t quiet = 0;
    uint32_t hushed = 0;          /* the errors that were not said for that */
    Name *first_hushed = nullptr; /* what the first said, if it is asked for */
    /* to know, by what it was before, whether something had an error */
    [[nodiscard]] uint32_t failures() const
    {
        return errors + hushed;
    }
    /* a part of the language this front end does not have yet */
    void unsupported(Location at, const char *what);
    /* `code` has not been reported there.  now it is taken to be */
    bool is_first(Location at, const char *code);

  private:
    bool written_level(Lint lint, Location at, LintLevel &level) const;

    void report(Location at, const char *code, const char *format,
                va_list arguments);
    bool is_not_for(const Module &user, const Stability *is) const;
    void refuse_unstable(const Module &user, Location use, Name feature);
    const Stability *stability_at(Location at);
    const Stability *stability_of(Location at, const Module *in);
    size_t sorted_stable_ranges = 0;
    struct Reported {
        Location at;
        const char *code = nullptr;
    };
    OwnedArray<Reported> reported;
    OwnedArray<NameEntry> names;
    OwnedMap<common::StringKey, uint32_t> index; /* of names */
    struct NameInModule {
        const Module *module = nullptr;
        Name name;
        bool operator==(const NameInModule &) const = default;
        uint64_t hashed() const
        {
            return std::bit_cast<uintptr_t>(module) + name.id;
        }
    };
    OwnedMap<NameInModule, Definitions *> definitions_by_name;
};

/* whether code in `from` may name what is visible so */
bool sees(const Module *from, Visibility visibility);
/* is_marked: `of`, or a variant of it, is #[non_exhaustive].  To another crate
   it may have more than is written */
bool is_open_to(const Module &from, const Adt &of, bool is_marked);

/* the stand-in core's Rust source */
/* has_core: the text for the directory of core's own sources, some of which
   it has as modules */
std::string_view prelude_source(Pool &pool, bool has_core, bool is_newer);
/* core::simd and std::simd, of the library's own files */
struct PortableSimd {
    std::string_view of_core, of_standard;
};
PortableSimd portable_simd_source();
/* core::arch; of the library's own files, if they are there */
/* the text that stands for a file of core_arch's; empty: it is read */
std::string_view arch_module(std::string_view name);
std::string_view arch_source(bool is_arm, bool is_newer);
/* more of a module of core or alloc: what later versions have in it */
struct NewerSource {
    const char *module;
    std::string_view text;
    /* a method of the module's types that the text has instead */
    const char *replaced = nullptr;
    /* the crate without a library has it already */
    bool needs_library = false;
};
List<const NewerSource> newer_sources(bool of_alloc);
std::string_view quad_source();
using StandardSource = std::array<std::string_view, 4>;
StandardSource standard_source(bool has_files, bool is_newer);
std::string_view testing_source(); /* what runs the tests of --test */
/* whether #[test] may be on it; it is said if not */
bool may_be_test(Unit &unit, const Function &f);
/* ... and what calls it, for a crate that says how; empty: it does not */
std::string_view test_main_source(Unit &unit);

/* the keywords' names, the first interned: by TokenKind */
void intern_keywords(Unit &unit);
/* which is written r#name (in some edition) */
bool is_keyword(Name name);
/* f's own body, if it is not read yet */
void read_body(Unit &unit, Function &f);
/* c's own value, if it is not read yet; null: it has none */
Expression *read_value(Unit &unit, Constant &c);
/* the tokens of one of the unit's texts, ended by TokenKind::End */
/* how a source's tokens are read */
struct Tokenizing {
    uint32_t edition = 2024;
    bool may_have_frontmatter = true;
    /* a comment that documents is #[doc = "..."], not only in a macro's call */
    bool keeps_documentation = false;
};
void tokenize(Unit &unit, const SourceText &source, OwnedArray<Token> &out,
              const Tokenizing &how = {});
/* c in UTF-8 */
void append_utf8(OwnedArray<uint8_t> &bytes, uint32_t c);
/* a crate from its root file's text on, its modules' files too */
void parse_crate(Unit &unit, uint32_t source, Module *root);
bool is_crate_name(std::string_view text);
/* #![written].  false: there is no crate */
bool parse_crate_attribute(Unit &unit, std::string_view written, Module *root);
/* a crate of the library that a program names by `extern crate`; null: the
   library has none of the name */
Module *crate_on_demand(Unit &unit, Name name);
/* core::simd, whose modules are many: for a crate that asks for it */
void read_portable_simd(Unit &unit);
/* every module's names bound to items, impls to their traits */
/* whether every module's names are known: an item may still be wrong */
void collect_items(Unit &unit);
/* ... of the crates that are there before the program's own */
void name_crates(Unit &unit);
/* those of a body that is read late (LateItems) */
void collect_late_items(Unit &unit);
/* the functions of each `reuse Trait::*;`, once names are bound
   (parse-delegation.cpp) */
void expand_delegations(Unit &unit);
/* what each `reuse a::b;` is (delegation.cpp) */
void resolve_delegations(Unit &unit);
/* ambiguous.cpp: E0659, of macros and of the crates and modules that a `use`
   begins with */
void check_ambiguous(Unit &unit);

/* the type is Self::name, or made of it (objects.cpp) */
bool names_own_type(const Unit &unit, const TypeSyntax *t, Name name);
bool names_own_type(const Unit &unit, const PathSegment &s, Name name);

/* where what d is among its names is written, and in which module */
Location written_at(const Definitions &d, Namespace n, const Module *&in);

} // namespace rust
#endif
