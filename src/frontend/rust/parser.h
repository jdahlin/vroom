/*
 * parser.h: the recursive descent parser of one source text
 * (reference.items, .statements, .expressions, .patterns, .types), in
 * parse-items.cpp, parse-expressions.cpp, parse-assignments.cpp,
 * parse-types.cpp, parse-macros.cpp and parse-builtin-macros.cpp.
 *
 * The first syntax error ends the parse: fail() reports it and goes to the
 * last token, End, at which every loop here stops.  So each function returns
 * a node, never null, and its caller need not ask.
 */
#ifndef VCC_FRONTEND_RUST_PARSER_H
#define VCC_FRONTEND_RUST_PARSER_H

#include "macros.h"

namespace rust
{

/* #[name(arguments)] or #[derive(name)] of a macro */
struct AttributeMacro {
    const MacroRules *macro = nullptr;
    MacroRule::Use use = MacroRule::Use::Attribute;
    Location at;
    List<Token> arguments;
    /* the attribute's tokens, which it is not given */
    uint32_t from = 0, to = 0;
};

struct AttributeRule;

/* one of attributes.cpp's, where it is written */
struct AttributeUse {
    const AttributeRule *rule = nullptr;
    Location at;
    Name argument;         /* the first, or linkage's text */
    bool is_inner = false; /* #![...] */
};

/* what all of an expression is, for what is said of parentheses around it
   (unused-parentheses.cpp) */
enum class Enclosed : uint8_t {
    Assigned,
    AssignedOrElse, /* let p = v else { } */
    Argument,
    MethodArgument,
    Index,
    Returned,
    Broken,
    BlockValue,
    ArmValue,
    ClosureBody,
    Condition,
    WhileCondition,
    Iterated,
    Matched,
    LetValue,
};

/* ... and a pattern: what `(a | b)` and `(mut a)` need them for */
struct PatternPlace {
    bool keeps_alternatives = false, keeps_mutable = false;
};

/* what the attributes that are read next belong to */
enum class Around : uint8_t {
    Unsaid,
    Crate,       /* #![...] at its start */
    InnerModule, /* ... at a module's */
    Module,
    Block,
    Trait,
    InherentImpl,
    TraitImpl,
    Foreign,
    Field,
    Variant,
    Parameter,
    Generic,
    Predicate,
    Expression,
    Arm,
    PatternField,
};

/* one of a #[repr(...)]'s */
struct ReprHint {
    enum class Kind : uint8_t {
        C,
        Rust,
        Transparent,
        Simd,
        Integer,
        Align,
        Packed
    };
    Kind kind = Kind::C;
    Location at;
};

/* is a word of `choices`, which have a space between them */
bool is_choice(std::string_view choices, std::string_view word);

/* what one #[doc(...)] says, as far as it is not good everywhere */
struct DocUse {
    enum class Kind : uint8_t { Alias, Keyword, Inline, NoInline };
    Kind kind = Kind::Alias;
    Location at;
    std::string_view text;
};

struct Attributes {
    List<DocUse> docs;
    List<AttributeUse> uses;
    List<ReprHint> hints;
    /* what a target_feature names that the target does not have */
    Location unknown_feature_at;
    std::string_view unknown_feature;
    /* #[stable], #[unstable] */
    bool has_stability = false;
    bool is_deprecated = false;
    Name deprecated_note;
    Stability stability;
    List<Name> allowed;        /* #[allow_internal_unstable(a, b)] */
    bool is_default = false;   /* #[default] */
    bool is_intrinsic = false; /* #[rustc_intrinsic]: core's */
    /* the symbol of an item that is called name, null if its path makes it */
    Name symbol_of(Name name) const
    {
        if (link_name || !keeps_name)
            return link_name;
        return name;
    }
    uint32_t derives = 0;
    List<Derived> derived;
    bool is_pointee = false;  /* #[pointee] */
    Location dumps_variances; /* #[rustc_dump_variances] */
    bool may_dangle = false;
    bool keeps_name = false;
    Name link_name;       /* what #[link_name] or #[export_name] says */
    bool is_weak = false; /* #[linkage = "extern_weak"] */
    Placement placement;
    bool is_allocator = false; /* #[global_allocator] */
    bool is_panic_handler = false;
    bool is_allocation_handler = false; /* #[alloc_error_handler] */
    /* #[rustc_deprecated_safe_2024]: unsafe since then */
    bool was_safe = false;
    bool inherits_overflow = false;
    bool is_inline = false;
    bool is_naked = false;
    bool is_main = false;     /* #[rustc_main] */
    List<Path *> defines;     /* #[define_opaque(...)] */
    bool no_prelude = false;  /* #[no_implicit_prelude] */
    bool may_overlap = false; /* #[marker] */
    bool is_fundamental = false;
    bool must_use = false;
    bool must_not_suspend = false;
    bool has_minor_destructor = false; /* #[rustc_insignificant_dtor] */
    bool is_open = false;              /* #[non_exhaustive] */
    /* #[cfg(...)] that does not hold, #[test]: the item is not there */
    bool is_left_out = false;
    bool is_reserved = false; /* #[rustc_reservation_impl] */
    /* #[macro_export], #[macro_use] */
    bool is_exported = false, keeps_macros = false;
    bool has_local_inner = false; /* macro_export's local_inner_macros */
    bool is_built_in = false;     /* a macro of the compiler's own */
    /* #[macro_use(a, b)] */
    bool names_macros = false;
    List<Name> macros;
    /* #[path = "..."] */
    List<uint8_t> path;
    bool has_bad_path = false;
    Representation representation;
    /* #[lang = "..."] or #[rustc_diagnostic_item = "..."] of core */
    Name lang;
    /* one that is not known, which an item that is left out may have */
    Name unknown;
    Location unknown_at;
    bool is_unknown_path = false; /* `a::name` */
    /* #[rustc_layout_scalar_valid_range_start(1)] */
    bool is_never_null = false;
    bool is_promotable = false;
    bool is_tracked = false;      /* #[track_caller] */
    Location tracked_at;          /* ... where that is */
    bool is_internal = false;     /* #[rustc_std_internal_symbol] */
    bool never_panics = false;    /* #[rustc_nounwind] */
    bool is_unchecked = false;    /* #[rustc_do_not_const_check] */
    bool is_compile_time = false; /* #[rustc_comptime] */
    bool is_of_type = false;      /* #[rustc_always_gca] */
    Features features = 0;
    uint32_t constant_arguments = 0;
    bool is_test = false;
    Location test_at;
    bool is_test_item = false; /* #[test_case] */
    TestCase test;
    /* #[proc_macro], #[proc_macro_attribute], #[proc_macro_derive(..)] */
    MacroFunction makes_macro;
    bool is_macro_function = false;
    Implementable implementable;     /* #[eii]: at says it is there */
    List<Implementation> implements; /* functions and statics of others */
    /* allow(overflowing_literals) */
    bool allows_overflow = false;
    /* their ranges are not known yet */
    List<LintRange> levels;
    uint32_t immediate_bits = 0;
    /* the macro of the first attribute that is one, and those that #[derive]
       names (parse-attribute-macros.cpp) */
    AttributeMacro macro;
    List<AttributeMacro> derived_by;
    /* what they are given: the tokens from the item's first attribute on */
    uint32_t begins = 0;
};

/* a function's body, read once the crate's items are: it may call a macro by
   a path to one that is defined after it.  So may a constant's value, and what
   is a call among the items themselves */
/* a place in the tokens */
struct Stream {
    List<Token> tokens;
    uint32_t position = 0;
    Token current;
    uint32_t nested = 0; /* Unit::nestings */
    /* the parser's own, which an included file has others of */
    const char *beside = "", *inside = "";
};

/* a macro's call: what is between its delimiters, and what it became */
struct ReadCall {
    List<Token> given, made;
};

/* the directory a path's last name is in, ended by its separator */
const char *directory_of(Unit &unit, const char *path);

/* #[requires(c)], #[ensures(|result| c)]: at its delimiter */
struct ContractClause {
    Stream at;
    bool is_there = false;
};
using Contract = std::array<ContractClause, 2>;

struct UnreadBody {
    enum class Kind : uint8_t { Function, Constant, Items, Read };
    Kind kind = Kind::Function;
    Block *into = nullptr;
    Function *function = nullptr; /* ... whose body it is */
    const Contract *contract = nullptr;
    Constant *constant = nullptr;
    /* Items: an impl or a trait, whose attributes were read */
    const Attributes *given = nullptr;
    /* ... Parser's */
    const char *beside = "", *inside = "";
    List<Token> tokens;
    uint32_t position = 0;
    Module *scope = nullptr;
    const MacroRules *textual = nullptr;
    uint32_t nested = 0; /* Unit::nestings */
    uint32_t expansions = 0;
    uint32_t depth = 0;
    bool allows_overflow = false;
    BodyPlace place;
    bool has_items = false; /* a late one's (late-bodies.cpp) */
};

struct Delegation;
struct GlobDelegation;

void read_bodies(Unit &unit, OwnedArray<UnreadBody> &bodies);
/* late-bodies.cpp */
bool is_read_late(Unit &unit, const UnreadBody &body);
const UnreadBody *kept_body(Unit &unit, const UnreadBody &body);

/* while it is there, the unit's lists of items are only of those that a late
   body has: they are in their modules once they are collected, and who goes
   through the unit's goes on where it was */
class LateItems
{
  public:
    explicit LateItems(Unit &of);
    ~LateItems();
    LateItems(const LateItems &) = delete;
    LateItems &operator=(const LateItems &) = delete;

  private:
    void swap();

    Unit &unit;
    OwnedArray<Function *> functions;
    OwnedArray<Adt *> adts;
    OwnedArray<Constant *> constants;
    OwnedArray<Impl *> impls, refusals, typed_impls;
    OwnedArray<Trait *> traits;
    OwnedArray<Alias *> aliases;
    OwnedArray<Module *> modules;
    OwnedArray<Import *> imports;
    OwnedArray<UseTree> use_trees;
    OwnedArray<const Import *> refused_imports;
    Unit::Named named;
};

class Parser
{
    friend class FormatParser;
    friend class FormatSpecs;
    friend class AssemblyParser;

  public:
    /* the text is all of `into`'s.  includer: the parser of the file whose
       `mod` this one is, or null */
    Parser(Unit &crate_unit, OwnedArray<UnreadBody> &function_bodies,
           uint32_t source_number, Module *into, const Parser *includer);
    /* ... of a function's body */
    Parser(Unit &crate_unit, OwnedArray<UnreadBody> &function_bodies,
           const UnreadBody &body);
    ~Parser()
    {
        unit.is_cut = unit.is_cut || (failed && !unit.quiet);
    }
    Parser(const Parser &) = delete;
    Parser &operator=(const Parser &) = delete;
    bool has_failed() const
    {
        return failed;
    }
    /* the file's items */
    bool crate_attribute();
    void file();
    /* a block as `into` */
    void function_body(Block &into, Function *function,
                       const Contract *contract);
    void constant_value(Constant &of);
    /* the functions of a `reuse Trait::*;` */
    void expand_delegation(const GlobDelegation &all, const Trait &t,
                           OwnedArray<Function *> &out);
    /* a call among items; false: its macro is not there yet, unless is_last */
    bool late_items(bool is_last, const Attributes *given);
    /* where the files of its modules are: the directory of the file, ended by
       a slash, and the one for its own modules', which a file m.rs has in m/
       (reference.items.mod.outlined) */
    const char *beside = "", *inside = "";

  private:
    /* where the parser is: in a file, or in what a macro's call became */
    /* a rule's side as it is read, and the variables of its matcher */
    struct MacroNodes {
        OwnedArray<MacroNode> nodes;
        OwnedArray<Name> variables;
        bool is_matcher = false;
    };
    struct ItemMacro {
        Stream outside;
        bool needs_semicolon = false;
    };
    /* where an item of core begins, and what had been made before it */
    struct ItemStart {
        Stream at;
        uint32_t depth = 0, inner_depth = 0;
        Module *scope = nullptr;
        size_t functions = 0, adts = 0, traits = 0, impls = 0, refusals = 0,
               constants = 0, aliases = 0, lang_items = 0;
        /* of the item around it */
        bool may_be_refused = false;
    };

    /* ---- tokens ---- */
    bool at(TokenKind kind) const
    {
        return current.kind == kind;
    }
    const Token &ahead(uint32_t n) const;
    void advance();
    bool take(TokenKind kind);
    void refuse_string_suffix();
    void expect(TokenKind kind);
    /* the first half of `>>`, `&&`, `||`, `>=` taken as one token */
    void split(TokenKind rest);
    bool take_greater();
    void fail(const char *wanted);
    /* to the End, as after an error */
    void stop();
    void unsupported(const char *what);
    Name field_name();
    bool is_reserved() const;
    bool is_reserved(Name name, uint32_t edition) const;
    Name identifier();
    bool is_forced(Name name) const;
    bool at_word(const char *word) const;
    bool at_box() const;

    /* ---- items ---- */
    Attributes attributes(Around around = Around::Unsaid);
    /* ... attributes.cpp */
    const char *ill_formed(const AttributeRule &rule) const;
    bool check_attribute(Attributes &given, Location at, Name name,
                         bool is_wrapped);
    List<AttributeUse> with_use(List<AttributeUse> before, AttributeUse last);
    uint64_t place_of_item(Around around) const;
    uint64_t place_of_function(Around around, uint32_t first) const;
    uint64_t place_here(Around around) const;
    static bool is_known_attribute(std::string_view name);
    void check_doc(Attributes &given);
    bool check_doc_alias(const Token &text);
    void check_doc_test(uint32_t n);
    void check_docs(const List<DocUse> &docs, uint64_t where);
    void check_places(const Attributes &given, uint64_t where);
    void refuse_unknown(const Attributes &given);
    bool at_function() const;
    void misplaced_test(const Attributes &given);
    bool macro_function(Name name, Attributes &given);
    void declares_implementable(Attributes &given, Location at, bool is_unsafe);
    bool implements(Attributes &given, bool is_unsafe);
    void refuse_implementable(const Attributes &given, Around around);
    void misplaced_implementable(const Attributes &given);
    Implementable *implementable(const Attributes &given, Function *f,
                                 Constant *c);
    void names_implementable(Attributes &given, Location where);
    void keep_implementable(Implementable *made);
    void refuse_test(const Attributes &given);
    void represent(Attributes &given);
    /* ---- attribute-arguments.cpp ---- */
    /* a cfg's condition: the token behind it, and what is wrong */
    struct Condition {
        uint32_t end = 0;
        const char *code = nullptr;
        Name predicate; /* that is not one, */
        Location at;    /* and where it is */
    };
    Condition condition_from(uint32_t n) const;
    bool check_condition(Location where, uint32_t n, uint32_t end,
                         std::string_view of);
    const char *ill_formed_names(std::string_view names) const;
    uint32_t alignment();
    bool check_literal();
    bool check_value();
    void check_text(std::string_view of, bool is_crates);
    uint64_t represented_bytes(Location where, bool is_align);
    void check_hints(const List<ReprHint> &hints, bool is_struct, bool is_enum,
                     bool is_union);
    void check_lint_names();
    std::string_view named_text(std::string_view name, bool &is_there) const;
    void check_link(Location where);
    void target_features(Attributes &given);
    List<uint8_t> test_text(const char *name);
    void linkage(Attributes &given);
    void written_items(const OwnedArray<uint8_t> &text, Location at);
    /* a type's <T: A> and `where T: B`, as they are written */
    struct HeaderText {
        List<Token> generics, conditions;
    };
    List<Token> written_since(uint32_t from) const;
    void written_derives(const Adt &a, uint32_t derived,
                         const HeaderText &written);
    void attribute(Attributes &given);
    void skip_library_path();
    void read_later(UnreadBody made);
    void refuse_rest(Function &f, Location where, Name convention);
    void begin_list(Block &into, const Function &f);
    UnreadBody unread(UnreadBody made) const;
    /* parse-delegation.cpp */
    struct Delegates {
        Location at;
        Visibility visibility;
        Impl *impl = nullptr;
        Trait *trait = nullptr;
    };
    bool at_delegation() const;
    void begin_delegation();
    Function *delegate(const Path &prefix, const PathSegment &s,
                       const PathSegment &name, const Delegates &of);
    void delegations(const Delegates &of, OwnedArray<Function *> &out);
    void refuse_other(const GlobDelegation &all, const Trait &t, Name name,
                      const char *what);
    void duplicate_member(const Impl &i, const Function &f, Location where);
    void delegate_all(const Delegates &of, const Path &prefix);
    void value_of(Constant *c);
    bool is_for_later();
    bool calls_later_macro();
    bool writes_later_macro(const MacroRules &m, uint32_t level);
    List<Token> tokens_between(uint32_t first, uint32_t last) const
    {
        return {.items = tokens.items + first, .count = last - first};
    }
    bool has_later_member();
    bool has_later_derive();
    bool is_later_derive();
    void derived_helpers(OwnedArray<Name> &out);
    bool is_later_attribute(const OwnedArray<Name> &helpers_here);
    List<Derived> with_derived(List<Derived> before, Derived last);
    void derive_list(Attributes &given, bool is_constant);
    void inner_attributes(Attributes &given, Around around = Around::Unsaid);
    void check_lint(const Token &t);
    void lint_level(Attributes &given, LintLevel level);
    /* the levels are for the tokens from first to last */
    void stability(Attributes &given, bool is_stable);
    void deprecated(Attributes &given);
    void check_parentheses(uint32_t from, const Expression *e, Enclosed as);
    void check_parentheses(uint32_t from, const Pattern &p,
                           const PatternPlace &in);
    void check_parentheses(uint32_t from); /* a type */
    void check_symbols(const Attributes &given, const char *what);
    void check_unsafe_code(const Attributes &given, const Function &f,
                           Location at, bool is_method);
    void keep_levels(const Attributes &given, uint32_t first, uint32_t last);
    bool has_commas(uint32_t n) const;
    uint32_t item_end() const;
    bool configuration();
    bool is_version_since(std::string_view wanted) const;
    bool target_configuration();
    void skip_attribute_arguments();
    void item(const Attributes &given);
    void known_item(const Attributes &given);
    bool at_union() const;
    Lifetime lifetime();
    List<Lifetime> lifetimes();
    void outlived_by(TypeSyntax &t);
    TypeSyntax *named_type(Name name, Location at);
    void skip_item();
    bool at_item() const;
    Visibility visibility();
    void refuse_visibility();
    bool at_nameless_item() const;
    Module *ancestor();
    void module(Visibility visible, const Attributes &given);
    void file_module(Module *m, const Attributes &given);
    void name_crate(Name name, Name other, Import *by);
    void external_crate(Visibility visible, const Attributes &given);
    void macro_crate(const Attributes &given, Name name, Location where);
    void find_macro_crates();
    Function *function(bool in_block);
    void refuse_bodiless(Function *f, const char *text);
    void make_compile_time(Function &f, bool is_only, bool is_constant);
    void make_intrinsic(Function &f);
    std::string_view attribute_text();
    struct ExternalItems {
        Convention convention;
        bool intrinsics = false, instructions = false;
    };
    void external_items(const ExternalItems &of);
    bool at_named_parameter() const;
    void function_parameters(Function *f);
    void self_parameter(OwnedArray<Parameter> &out);
    void misplaced_self(const Function &f);
    void structure(Visibility visible, const Attributes &given, bool is_union);
    void enumeration(Visibility visible, const Attributes &given);
    void variant_fields(Variant &v);
    void constant(Visibility visible, const Attributes &given);
    /* without the `;`, or a where clause before it */
    Alias *alias(bool declared_only, Visibility visible);
    Alias *associated_alias(bool declared_only);
    void use_declaration(Visibility visible);
    void name_in_passing(Name name);
    bool is_nested_use = false; /* within its {} */
    Location use_at;            /* the word `use` */
    Path *path_so_far(const OwnedArray<PathSegment> &prefix, Location where);
    void use_tree(Visibility visible, bool is_global,
                  OwnedArray<PathSegment> &prefix);
    /* what is in a trait or an impl */
    struct Members {
        OwnedArray<Function *> functions;
        OwnedArray<Alias *> types;
        OwnedArray<Constant *> constants;
    };
    void trait(Visibility visible, const Attributes &given);
    void check_auto_trait(const Trait &t);
    void alias_impl(const Trait &t);
    bool starts_generics();
    void implementation(const Attributes &given, bool is_partial,
                        bool is_reserved);
    void implementation_members(Impl *i, Members &out);
    void trait_members(Trait *t, Members &out);
    Constant *associated_constant(Function *f);
    void give_value(Function *f, Constant *c, Location starts, bool has_value);
    void function_qualifiers(Function *f);
    void refuse_async(std::string_view what);
    Convention calling_convention();
    TokenKind behind_convention(uint32_t n) const;
    void external_block();
    /* an error, for which nothing else is left unsaid */
    void refuse(Location at, const char *code, std::string_view what);
    void refuse_bindings(const PathSegment &s);
    Generics generics();
    void
    refuse_dependent(Generic &g, uint32_t from,
                     const OwnedArray<Generic> &before,
                     const OwnedArray<LifetimeParameter> &lifetimes_before);
    /* those of the impl or trait whose members are read */
    const Generics *generics_around = nullptr;
    /* may_be_unsized: a ?Sized among them */
    ItemStart begin_item();
    /* true: it is left out, and what follows it is next */
    bool end_item(const ItemStart &start);
    void bounds_of(TypeSyntax *t, List<Path *> &out, bool &may_be_unsized,
                   OwnedArray<Predicate> &predicates);
    void associated_bounds(PathSegment &s);
    Constness constant_bound();
    void refuse_conditional(uint32_t first);
    void refuse_polarity(Location starts, Constness constness);
    bool goes_on_with_bounds();
    bool restricts_impls() const;
    void make_async(Path &p);
    void bounds(List<Path *> &out, bool &may_be_unsized);
    void where_clause(Generics &of);
    bool higher_ranked();
    bool is_lifetime_predicate();
    [[nodiscard]] bool at_closure_binder() const;
    void element(OwnedArray<Expression *> &items);
    void argument(OwnedArray<Expression *> &items, Enclosed as);
    void cannot_remove(Location where);
    void captured_generics();

    /* ---- types and patterns ---- */
    TypeSyntax *type();
    TypeSyntax *implemented_type(TypeSyntax *t);
    void begin_path(Path &into);
    Path *path(bool in_expression);
    PathSegment segment(bool in_expression);
    TypeSyntax *generic_argument();
    Expression *constant_argument(bool is_operand);
    List<Token> tokens_read(uint32_t from, size_t calls);
    /* those in the constants that are being read */
    OwnedArray<ReadCall> calls_read;
    uint32_t constants_read = 0;
    Expression *expression_with_tokens(bool is_operand);
    bool require_direct(const Expression &e);
    void generic_arguments(PathSegment &s);
    void function_arguments(PathSegment &s);
    Pattern *pattern();
    Pattern *pattern_alternative();
    bool is_after_name(uint32_t n) const;
    /* the functions of a `const trait` or an `impl const` */
    bool are_constant = false;
    /* the "..." behind the `extern` read last, C's if there is none; no name:
       no `extern` */
    Name convention_name;
    /* the `reuse` before an impl */
    Location reuses_impl;
    /* a `[const] A` is about the constness of what it is in */
    bool allows_conditional = false;
    /* the others */
    OwnedArray<Location> conditional;
    Pattern *pattern_path();
    Pattern *pattern_literal();
    void range_end(Pattern *p);
    bool at_pattern_literal() const;
    bool at_other_expression() const;
    bool at_range_to() const;
    /* has_equal: the `>` that ends them has a `=` behind it */
    uint32_t behind_arguments(bool &has_equal) const;
    void bare_object(TypeSyntax &t);
    void predicate_of(TypeSyntax *t, OwnedArray<Predicate> &out);
    bool at_associated(TokenKind after) const;
    void field_patterns(Pattern *p, TokenKind end);

    /* ---- expressions ---- */
    Expression *make(Expression::Kind kind, Location where);
    Expression *expression();
    /* no `Name { }`: a condition's, a scrutinee's */
    Expression *expression_before_block();
    Expression *binary(uint32_t least);
    Expression *operators(Expression *left, uint32_t least);
    Expression *unary();
    Expression *postfix(Expression *e);
    Expression *primary();
    Expression *path_expression();
    Expression *try_block();
    Expression *struct_literal(Path *of);
    /* (a, b) = e (parse-assignments.cpp) */
    Expression *assignment(Expression *e);
    Pattern *assigned_pattern(Expression *e, OwnedArray<Statement> &out);
    void assigned_fields(Pattern *p, List<Expression *> operands,
                         OwnedArray<Statement> &out);
    Expression *parenthesized();
    Expression *array();
    void match_of_if(Expression &e);
    Expression *if_expression();
    Expression *condition();
    Expression *loop_expression(const Token &label);
    Expression *group();
    Expression *match_expression(Expression *of);
    Expression *yeet();
    void joined_bytes(const Expression &e, OwnedArray<uint8_t> &out);
    Expression *environment(Expression *call, TokenKind end, bool is_option);
    List<uint8_t> module_path();
    Path *library_path(Location at,
                       common::VspanRange<const char *const> names);
    Expression *block_expression();
    Expression *jump();
    Expression *closure();
    /* the language's own, after its ! */
    Expression *built_in_macro(Path *name);
    Expression *token_macro(Name macro, TokenKind end, Expression *call);
    Expression *concatenated(Expression *call, TokenKind end);
    Expression *field_offset(Expression *call, TokenKind end);
    void unknown_macro(const Path &name);
    /* parse-assembly.cpp */
    Expression *assembly(Expression *call, Name macro, TokenKind end);
    void global_assembly(Path *name);
    void refuse_naked(const Function &f, const Attributes &given);
    void handler(Function &f, const Attributes &given);

    /* ---- format_args! (parse-format.cpp) ---- */
    Expression *format_arguments(Location call, bool ends_line);
    Expression *name_expression(Name name, Location where);
    Path *library_path(std::string_view text, Location where);
    Expression *library_call(std::string_view path, Location where,
                             const OwnedArray<Expression *> &arguments);
    Expression *borrowed(Expression *e);
    Expression *borrowed_array(const OwnedArray<Expression *> &elements,
                               Location where);
    Expression *number_expression(Bits value, Location where);
    Expression *string_expression(List<uint8_t> text, Location where);

    Block *block();
    void statement(OwnedArray<Statement> &out, Expression *&tail);
    void attributed_statement(OwnedArray<Statement> &out, Expression *&tail);
    Expression *statement_expression(bool &is_complete);
    void expression_statement(OwnedArray<Statement> &out, Expression *&tail);
    void let_statement(OwnedArray<Statement> &out);
    void last_is_tail(OwnedArray<Statement> &out, Expression *&tail);
    bool is_one_primary();
    [[nodiscard]] bool at_try_block(TokenKind behind) const;
    Expression *endless(Location where);
    Expression *ascribed(Expression *value, TypeSyntax *to);

    /* ---- macros ---- */
    uint32_t closing(uint32_t open) const;
    void go_to(uint32_t place);
    void skip_tree();
    void macro_definition(const Attributes &given);
    MacroRule macro_rule(bool has_arrow);
    void rule_side(MacroNodes &out);
    void item_macro(Visibility visible, const Attributes &given);
    void define_macro(Module *in, const MacroRules *m);
    void macro_expression_of_variables(MacroNodes &out,
                                       const MacroNode &dollar);
    void macro_nodes(MacroNodes &out, uint32_t end);
    void macro_repetition(MacroNodes &out, Location dollar);
    bool macro_variable(MacroNodes &out, Location dollar, Name name);
    bool begins(Fragment fragment) const;
    bool group_begins(Fragment wanted) const;
    void fragment(Fragment fragment);
    List<Token> matched_tokens(Fragment kind);
    bool match_rule(const MacroRule &rule, uint32_t end,
                    const MatchEvent *&last);
    bool at_macro_call() const;
    bool at_bang(uint32_t n) const;
    Stream here() const;
    void go_back(const Stream &to);
    void nest();
    void note_call(const Path &name);
    bool expand(const MacroRules &called, const Path &name, Stream &outside);
    bool expand_rules(const MacroRules &m, MacroRule::Use use, uint32_t end,
                      Location call, OwnedArray<Token> &made);
    bool run_program(const MacroRules &m, uint32_t end, Location call,
                     OwnedArray<Token> &made);
    bool is_helper(const Attributes &given, Name name) const;
    /* the attributes that a derive of the item here has */
    List<Name> helpers;

    /* ---- macros as attributes (parse-attribute-macros.cpp) ---- */
    const MacroRules *attribute_macro(MacroRule::Use use);
    bool item_attribute(Attributes &given);
    /* what is at `at` asks for a feature (gates.cpp) */
    void gate(Location at, std::string_view feature, std::string_view what);
    void gate_attribute(Location at, Name name);
    void gate_arguments(Name name);
    /* at a constant's `<` or `where`, if it has one */
    void gate_generic_constant();
    /* p, whose fields are named */
    void gate_qualified(const Path &p);
    void gate_condition(Location at, Name name);
    void gate_convention(Location at, Name name);
    void gate_macro(Location at, Name name);
    bool is_of_impl = false; /* the alias() that is next */
    bool enter_attribute(const Attributes &given, const AttributeMacro &by,
                         Stream &outside);
    void attributed_item();
    void item_with(const Attributes &given);
    /* the attributes that derive before a macro's own: not for that */
    OwnedArray<Token> *derives_before = nullptr;
    void restore_derives(const List<Token> &item, const List<Token> &given,
                         OwnedArray<Token> &made);
    bool configure_attribute(uint32_t from, uint32_t end, uint32_t derived,
                             const Token &hash, OwnedArray<Token> &out);
    void skip_configured();
    void configure(uint32_t end, const AttributeMacro &by,
                   OwnedArray<Token> &out);
    void leave(const Stream &outside);
    const MacroRules *called_macro(const Path &name);
    bool is_selection(const Path &name) const;
    bool traces(const Path &name) const;
    bool is_inclusion(const Path &name) const;
    bool included_file(uint32_t &file, bool is_raw);
    bool enter_file(const Path &name, bool are_items, Stream &outside);
    bool enter_selection(const Path &name, Stream &outside);
    bool enter_unwrapped(Stream &outside);
    bool enter_call(const Path &name, Stream &outside);
    Expression *macro_expression(Path *name);
    Expression *called_expression(const Path &name, Stream &outside);
    Expression *last_call(Path *name);
    bool is_left_out_here();
    TypeSyntax *pattern_type();
    void field_type(TypeSyntax &t);
    TypeSyntax *macro_type(Path *name);
    Pattern *macro_pattern(Path *name);
    bool macro_statement(OwnedArray<Statement> &out, Expression *&tail);
    bool enter_item_macro(ItemMacro &call);
    void leave_item_macro(const ItemMacro &call);

    Unit &unit;
    OwnedArray<UnreadBody> &bodies;
    const uint32_t source;
    /* the module or block the current token is in */
    Module *scope;
    const Parser *const outer;
    /* the crate that the $crate of the `use` being read is */
    Module *use_crate = nullptr;
    /* the function whose body's block is the next one */
    Function *body_of = nullptr;
    /* `mod m { }` around the current token */
    uint32_t inline_modules = 0;
    List<Token> tokens;
    Token current;
    uint32_t position = 0;
    bool failed = false;
    /* recover.cpp: what goes on behind an error */
    bool recovers() const;
    bool refuse_conflict();
    bool resume(const Stream &open);
    Expression *wrong_expression(Location where);
    bool takes_missing_semicolon();
    bool list_goes_on(TokenKind end);
    bool resume_behind(const Stream &open);
    bool no_struct = false;
    static constexpr uint32_t deepest_nesting = 1000;
    uint32_t depth = 0;
    bool is_too_deep() const
    {
        return depth > deepest_nesting || port::stack_guard_low();
    }
    PatternPlace pattern_place; /* of the pattern that is next */
    uint32_t inner_depth = 0;   /* of types and patterns in each other */
    uint32_t constant_blocks = 0;
    /* the last macro defined that is in scope here */
    const MacroRules *textual = nullptr;
    uint32_t nested = 0; /* Unit::nestings */
    /* the calls this is in what they became of */
    /* what is read is written for a #[derive(...)] */
    bool is_deriving = false;
    uint32_t expansions = 0;
    BodyPlace body_place; /* of the body that is read */
    /* the body being read is a function's of core: Block::refused */
    /* a pattern_type! that is never 0 was read */
    bool has_nonzero = false;
    const Pattern *field_values = nullptr;
    Block *lenient = nullptr;
    /* an item of core is being read: one that uses what is not supported yet
       is left out */
    bool may_be_refused = false, is_refused = false;
    bool in_slice_pattern = false;
    /* <T as Trait>::Name: A, of each Trait<Name: A> in the bounds of a T that
       are being read */
    OwnedArray<Predicate> *of_associated = nullptr;
    /* ... of the associated types of the trait it is in */
    OwnedArray<Predicate> *of_types = nullptr;
    /* what higher_ranked() and bounds() have found last */
    List<LifetimeParameter> last_binder;
    /* the binders of the bounds around, for the predicates made of them */
    List<LifetimeParameter> around_bound;
    List<LifetimeParameter> both_binders(const List<LifetimeParameter> &around,
                                         const List<LifetimeParameter> &inner);
    List<Lifetime> bound_lifetimes, captured_lifetimes;
    bool has_captures = false;
    /* the path that is being read, up to the segment that is next */
    const Path *leading = nullptr;
    TypeSyntax *bounded_type = nullptr;
    /* the function whose parameters or result is being read: what an `impl A`
       there is */
    void defined_by(const Attributes &given, Function *f, Constant *c);
    Function *impl_of = nullptr;
    bool is_in_impl = false; /* the function that is read is an impl's */
    bool is_foreign = false; /* it is in an `extern` block */
    const char *in_foreign(const char *where) const
    {
        if (is_foreign)
            return where;
        return nullptr;
    }
    /* where an `impl A` is not allowed, as an error calls it; null: it is, of
       a `let` too (impl_trait_in_bindings) */
    const char *no_impl_in = "paths";
    bool is_variable_type = false; /* it is that of a `let` */
    /* the `impl A` parameters whose bounds are being read */
    uint32_t open_impls = 0;
    /* within the bounds of one, where another is not */
    bool is_nested_impl = false;
    /* a type that is `where`, for no_impl_in; may_have_more: bare_object()'s
       + may follow */
    TypeSyntax *type_in(const char *where, bool may_have_more = true);
    TypeSyntax *constant_type(bool is_static);
    TypeSyntax *misplaced_impl(TypeSyntax *t);
    TypeSyntax *allowed_impl(TypeSyntax *t);
    TypeSyntax *parameter_of_bound();
    bool is_async_bound = false;
    bool is_of_trait = false; /* the function that is read */
    OwnedArray<TypeSyntax *> *opaques = nullptr;
    /* what stands before the `fn` that is next */
    Coroutine coroutine_next = Coroutine::None;
    /* the closure that is next has the attribute #[coroutine]; the one that is
       being read has a `yield` */
    void track(Function &f, const Attributes &given);
    void track_next(const Attributes &given, Location at);
    bool is_tracked_next = false; /* #[track_caller] is before it */
    bool is_coroutine_next = false, has_yield = false;
    /* the `move(value)`s in a closure's body: values that are found before
       the closure is made */
    struct MovedIn {
        MovedIn *outer = nullptr;
        OwnedArray<Statement> made;
    };
    MovedIn *moved_in = nullptr;
    uint32_t moved_numbered = 0;
    void calls_make(Expression *around, Expression *e);
    Expression *moved_expression();
    Expression *behind_moved(Expression *closure, const MovedIn &moved);
    Coroutine coroutine_word();
    bool at_coroutine_block() const;
    bool at_word_token(uint32_t n, const char *word) const;
    Expression *coroutine_expression();
    Expression *coroutine_closure(Expression *e);
    Expression *yield_expression();
    Expression *for_await(Expression *loop, const Token &label);
    void contract_clause(bool ensures);
    void written_contract(Contract &out);
    Expression *condition_of(const ContractClause &clause,
                             OwnedArray<Statement> &statements);
    Expression *library_call(Location at,
                             common::VspanRange<const char *const> names,
                             List<Expression *> arguments);
    void contract_body(Block &into, const Contract &contract);
    /* those of the attributes before the function that comes */
    Contract clauses;
    void returns_coroutine(Function *f, OwnedArray<TypeSyntax *> &found);
    void coroutine_body(Block &into, const Function &f);
    Pattern *binding_of(Name name, Location at);
    Expression *path_to(Name name, Location at);
    /* only to find where a fragment ends: blocks and calls are passed over,
       and nothing is defined */
    bool keeps_macros = false; /* #![macro_use] */
    bool is_last = false;      /* no macro is defined any more */
    bool matching = false;
    /* what is read is in an allow(overflowing_literals) */
    bool allows_overflow = false;
};

/* in decimal */
void append_number(OwnedArray<uint8_t> &out, Bits value);

} // namespace rust
#endif
