/*
 * program.h: what the checker and the lowering both ask about a crate's
 * types and items: the type a piece of syntax means, a signature, a layout,
 * which impl a trait has for a type, an integer constant's value.
 */
#ifndef VCC_FRONTEND_RUST_PROGRAM_H
#define VCC_FRONTEND_RUST_PROGRAM_H

#include "types.h"

namespace rust
{

/* the names in scope where a type is written: generic parameters and their
   arguments, an impl's (or a struct's) before a function's; Self */
class Checker;

struct Environment {
    Generics outer, inner;
    List<Type *> arguments;
    Type *self = nullptr;
    /* that of an impl without a trait: Self::Name has none to be looked up in */
    bool is_inherent = false;
    /* ... or the type that has these generics, in its own bounds */
    Adt *adt = nullptr;
    /* what declares Self::Name, in a trait or an impl of one */
    TraitRef trait;
    /* what private fields and methods may be named from */
    Module *module = nullptr;
    /* the block whose names and traits are in scope; null: the module's */
    Module *block = nullptr;
    /* in a function's body: `_`, and generic arguments left out */
    bool allows_unknown = false;
    /* the expressions hold what the checker found for another instance */
    bool is_stale = false;
    /* the function whose signature or body this is, with its arguments */
    const Type *function = nullptr;
    /* its Function::opaques, where they are not to stay `impl A` */
    List<Type *> opened;
};

struct SignatureTypes {
    List<Type *> parameters;
    Type *result = nullptr;
    /* of a bound on a closure: Fn, FnMut or, Move, any */
    Use called_by = Use::Move;
    bool states_use = false; /* ... which is then what the closure is */
    /* that bound, and what the names in it are */
    const Path *bound = nullptr;
    const Environment *bound_in = nullptr;
    List<LifetimeParameter> bound_binder;
};

/* an impl and the arguments of its generics */
struct MatchedImpl {
    Impl *impl = nullptr;
    List<Type *> arguments;
};

struct FoundImpl {
    Impl *impl = nullptr;
    List<Type *> arguments;
    /* those it is more special than, which have the items it does not: the most
       general one last */
    List<MatchedImpl> general;
};

/* what the body being checked knows of types: its generics' bounds, and in a
   trait's function that Self has the trait */
struct GenericScope {
    Environment in;
    /* the types of in's `where` predicates, as far as they are converted */
    List<Type *> subjects;
    uint32_t known_subjects = 0;
    bool is_converting = false;
    Type *projected = nullptr; /* TypeParameter::next */
    /* what holds beside, by other names: of the trait's item (stricter.cpp) */
    GenericScope *also = nullptr;
    /* its parameters may be anything (open_generics) */
    bool is_for_any = false;
};

/* a bound, and what named it: T: A, where trait A: B<Item = u8> */
/* the lints of how names are written (names-style.cpp) */
void check_style(Unit &unit);
void check_unused_macros(Unit &unit);       /* useless.cpp */
void check_lifetime_uses(Program &program); /* lifetimes.cpp */
void check_macro_variables(Unit &unit);     /* macro-variables.cpp */
void check_keyword_names(Unit &unit);       /* editions.cpp */
void check_unused_imports(Unit &unit);      /* unused-imports.cpp */
/* the lint dead_code (dead-code.cpp) */
class Program;
void check_dead_code(Program &program);
void report_not_snake(Unit &unit, const char *what, Name name, Location at);
void report_not_upper(Unit &unit, const char *what, Name name, Location at);

struct Bound {
    TraitRef trait;
    const Path *path = nullptr;
    const Environment *in = nullptr;
    const Bound *by = nullptr;
    /* a second one of the same trait: T: A, where T: A<Item = u8> */
    const Bound *other = nullptr;
};

/* how many impls of a trait may be meant; a type not found yet may match
   several */
enum class Match : uint8_t { None, One, Several };

/* what is asked that several impls may answer.  is_inner: by the impl that
   answers another question */
struct OpenQuestion {
    TraitRef asked;
    bool is_inner = false;
};

/* an associated type's name and its own arguments: Item, Item<T>
   (reference.items.associated.type.generics) */
struct Associated {
    Name name;
    List<Type *> arguments;
};

/* the predicates whose types are being converted, and which is */
struct Implying {
    const Predicate *all = nullptr;
    uint32_t next = 0;
    const Implying *outer = nullptr;
};

/* <type as Trait>::Name where the type is not known enough: `result` is an
   unknown until it is */
struct Projection {
    TraitRef from;
    Associated named;
    Type *result = nullptr;
    /* how many there were before it, each asked for by the one before */
    uint32_t depth = 0;
};

/* the value of e, a type's constant that is of a parameter not known yet */
struct OpenConstant {
    Expression *e = nullptr;
    Type *of = nullptr;
    Environment in;
    Type *result = nullptr;
};

/* an associated type that `dyn` names; two supertraits may each have one of
   the same name */
struct ObjectType {
    const Trait *trait = nullptr;
    Name name;
    /* which of the traits the object has (Program::owner_of) */
    uint32_t number = 0;
};

/* a bound that does not hold: the trait, or its type `binding`, which is not
   the wanted one */
struct Unmet {
    TraitRef trait;
    Name binding;
    Type *wanted = nullptr;
    /* it has the trait, but not for a constant */
    Constness constness = Constness::Never;
    /* whose bound it is: a parameter's own, or that of a `where` */
    Name of;
    const Predicate *predicate = nullptr;
    const Path *bound = nullptr;
};

/* what T::NAME is: an associated constant's function (Constant::function) as
   a Definition, or a number the language knows (u8::MAX) */
struct AssociatedConstant {
    Type *definition = nullptr;
    /* the number's, its bits or its value */
    Type *type = nullptr;
    Bits bits = 0;
    double floating = 0;
};

/* bits as type keeps them: extended from its width by its signedness */
/* whether a value of it is known as a number: an integer, a bool or a char */
bool is_number(const Type &t);
Bits integer_wrapped(Bits bits, const Type &type);
/* the float that bits are, width of them */
bool is_nan(Bits bits, uint32_t width);
Bits quad_of(const Expression &e);

class CrateLowering;

/* Box<dyn A> and Box<dyn A + Send> are one type here, and may have an impl
   each.  The first of them is meant, which is the last in the lists: std
   writes the second in terms of it */
bool may_have_twin(const Impl &i);

/* whether e, a field of something, is v's field i */
bool names_field(const Variant &v, uint32_t i, const Expression &e);

/* an impl, or a function of one, and what the types that it is for have in
   common (Program::head_of) */
struct ImplEntry {
    uint64_t head = 0;
    Impl *impl = nullptr;
    Function *function = nullptr;
};

/* an object has fewer bytes, as rustc has it: a size computed from this one
   does not wrap */
inline constexpr uint64_t largest_object = uint64_t{1} << 61;

class Program
{
  public:
    void require_dispatched(const Trait &of, Location at);
    explicit Program(Unit &crate_unit);

    Unit &unit;
    TypeTable types;

    /* ---- names and types ---- */
    Type *convert(const TypeSyntax &syntax, const Environment &in);
    /* the type a path of one or two segments names; null: none does (not
       reported) */
    /* the language's own type of the name written at a place; null: none */
    Type *type_of_path(const Path &path, uint32_t segments,
                       const Environment &in);
    /* <of as some trait>::name; null: no impl has one */
    Type *associated_type(Type *of, const PathSegment &s,
                          const Environment &in);
    /* <Self as from>::name; null: no such type, or no impl */
    Type *associated_type(const TraitRef &from, const Associated &named);
    /* what was asked of these, and since when: what types and which projections
       are newer */
    struct Asked {
        TraitRef of;
        uint32_t serial = 0;
        size_t first = 0, last = 0;
    };
    bool is_half_known(Type &t, const Asked &since);
    bool is_projected(const Type &unknown, const Asked &since);
    Type *associated_type(const TraitRef &from, const PathSegment &s,
                          const Environment &in);
    /* what a bound's Item<T> = U names in the bound's trait */
    bool is_ambiguous(const Path &path, uint32_t at, const Type &of,
                      const Environment &in);
    void refuse_named(const Path &path, const PathSegment &s);
    bool names_trait_item(const Path &path);
    /* what the path names that is no type, `of` the type before its last name;
       null: nothing */
    const char *kind_named(const Path &path, Type *of);
    /* E0747: one where a type is expected */
    void provides_constant(const TypeSyntax &syntax);
    /* the type that is converted next is a generic's argument */
    /* the path that is looked up next is a type, and no part of an expression's */
    bool is_written_type = false;
    bool is_argument = false;
    Type *ambiguous_type(Type *of, const PathSegment &s, const Environment &in);
    void misses_generics(Location at, const TraitRef &of, Name name);
    Associated associated(const TraitRef &from, const TypeBinding &binding,
                          const Environment &in);
    /* the trait that s, Self or a bounded generic, takes ::name from; none: it
       may be any */
    bool may_declare(const Path &bound, Name name);
    /* how many predicates' types are being converted, one for another */
    uint32_t predicate_depth = 0;
    /* the bounds of `self` whose traits are being converted */
    struct ConvertedBound {
        const Path *path;
        const Type *self;
        const ConvertedBound *outer;
    };
    const ConvertedBound *converted_bound = nullptr;
    uint32_t bounds_skipped = 0; /* as they are around it */
    void ambiguous_type(const PathSegment &s, Name name);
    TraitRef trait_declaring(const PathSegment &s, Name name,
                             const Environment &in);
    /* the types given to the generics `of` at s, or unknown ones */
    void refuse_bindings(const PathSegment &s);
    void refuse_arguments(const PathSegment &s);
    List<Type *> arguments_of(const PathSegment &s, const List<Generic> &of,
                              const Environment &in);
    /* the library's own item of the name (Unit::library), which it has */
    const Definitions &library_item(const char *name) const;
    /* core's item by its #[lang] or #[rustc_diagnostic_item], or null */
    Trait *lang_trait(const char *name) const;
    /* StructuralPartialEq: what derives PartialEq has it */
    const Trait *structural_trait = nullptr;
    Function *lang_function(const char *name) const;
    Type *metadata_of(Type *t);
    /* a type parameter t: Pointee<Metadata = ()> */
    bool is_thin(Type *t);
    /* t is a pointer of one word: a reference, raw or to a function */
    bool is_thin_pointer(const Type &t);
    /* the library's trait of the name, or null */
    Trait *core_trait(const char *name) const;
    /* ... which it has */
    Adt *lang_adt(const char *name) const;
    /* t or one of its supertraits is `wanted` */
    bool extends(const Trait &t, const Trait &wanted);
    /* t is named where `in` is, or a bound there says that a type has it */
    bool is_in_scope(const Trait &t, const Environment &in);
    bool is_named_in_scope(const Trait &t, const Environment &in);
    /* a unique type of a library's enum or struct */
    Type *prelude_type(const char *name, List<Type *> arguments);
    void require_type(const Type &t, const Module &in, Location at);
    Function *prelude_function(const char *name) const;

    /* ---- functions ---- */
    /* signature_of() with the types behind the opaque ones, for the
       lowering */
    SignatureTypes lowered_signature(Type *definition);
    /* reference.attributes.codegen.track_caller */
    bool is_tracked(Type *definition);
    bool is_callable_without_impl(Type *definition);
    bool is_tracked_closure(const Type &closure) const;
    /* that of traits, which all have an item of one name, that all the others
       are supertraits of, with supertrait_item_shadowing; null: none */
    const Trait *nearest_of(const OwnedArray<const Trait *> &traits,
                            const Environment &in);
    /* a closure's function: a reference to the closure, if it has captures,
       and its parameters */
    SignatureTypes closure_signature(Type *closure);
    /* the type behind the opaque one, by the body of its function
       (check.cpp) */
    Type *hidden_type(Type *opaque);
    /* ... by the body that says what it is: as far as it is known, in the
       middle of that body's own check; null: another says it */
    Type *opened_type(Type *opaque);
    Type *bound_type(const TypeSyntax &syntax, const Environment &in);
    /* ... anywhere: null if it is not known, or a function's own */
    Type *revealed_type(Type *opaque);
    /* `from`, or its supertrait that has the type */
    bool has_type(const Trait &t, Name name);
    TraitRef declaring(const TraitRef &from, Name name);
    /* what a trait's `fn f() -> impl A` gives, by the impl's; null: it is not
       known which, or it is the trait's */
    Type *refined_result(const Type &opaque);
    bool defines(const Function *function, const Constant *constant,
                 const Function &alias) const;
    bool names(const Path &path, const Function &alias, uint32_t level) const;
    /* no body says what the type of `type A = impl B` is */
    void refuse_unsaid(const Function &alias);
    /* one type may be found to be another that is not spelled as it */
    bool has_revealed_types() const;
    const Environment *kept(const Environment &in);
    /* what is being checked */
    Checker *checker = nullptr;
    /* types are asked about as they are when the program runs: an `impl A` that
       a function returns is what is behind it */
    bool is_erased = false;
    /* the crate whose impls are held against each other */
    const Module *coherent_in = nullptr;
    /* ... an `impl !A for T` there says that T never has A */
    bool has_negative_coherence = false;
    Type *opened_result(const Function &f, Environment &in);
    /* what <T as Trait>::Name stands for */
    Type *projected(const TypeParameter &p);
    /* how a call of f uses it, itself or through a reference */
    /* ... with that many arguments, if it is known */
    /* t is Fn, FnMut or FnOnce */
    Use use_of(const Trait &t) const;
    Use use_of_call(Type *f, int arguments = -1);
    /* the bounds in scope say that wanted.self() has the trait; the only one
       that does is `by` */
    Match match_bounds(const TraitRef &wanted, bool commits, const Bound *&by);
    /* what is said of the type, where it is of the trait */
    void bounds_about(Type *self, const Trait &trait, OwnedArray<Bound *> &out);
    /* ---- constness.cpp ---- */
    /* wanted, which holds, holds where a constant is made too */
    bool is_constant(const TraitRef &wanted, Constness in, Unmet &missing);
    bool condition_holds(const Path &bound, Type *of, const Environment &around,
                         Constness in, Unmet &missing);
    /* a t is dropped by what a constant may call */
    bool is_constant_drop(Type *t, Constness in, Unmet &missing);
    bool conditions_hold(Type &definition, Constness in, Unmet &missing);
    bool conditions_fail(const Generics &generics, uint32_t first,
                         const Environment &around, Constness in,
                         Unmet &missing);
    const Trait *trait_of_use(Use use) const;
    /* the instance with parameters as its generic arguments, whose bounds the
       scope is */
    Type *with_parameters(Type *definition);
    /* g's own type in what it is of, where `argument` is given for it */
    Type *parameter_for(const Generic &g, Type *argument);
    /* its parameters for of's, in a scope of their own: what in then has */
    void open_generics(const Generics &of, Environment &in);
    /* an argument a parameter could stand for */
    Type *some_argument(const Generic &g);
    List<Type *> joined(const List<Type *> &outer, const List<Type *> &inner);
    /* f for such arguments */
    Type *any_instance(Function &f);
    /* ... or the one of what is not generic */
    void open_scope(const Environment &in);
    Environment open_trait(Trait &t);
    /* of the function being checked; null: nothing generic is */
    GenericScope *scope = nullptr;
    /* a function is checked that is not made: `()` stands for each T, though it
       has not T's bounds, so no type of it has a layout */
    bool is_for_any = false;
    /* `type A<T> = <T as B>::C`: what it asks for is asked where it is used */
    bool is_of_alias = false;
    Environment environment_of(Type *definition);
    SignatureTypes signature_of(Type *definition);
    /* a trait's function as the impl for its Self has it, or itself (its
       default body); other functions as they are; null: no impl */
    Type *implementation_of(Type *definition);
    /* what a function's generics are called with: its impl's and its own,
       or Self, its trait's and its own */
    static uint32_t generic_count(const Function &f);

    /* ---- structs and enums ---- */
    /* what a's fields say of its generics (implied.cpp) */
    const List<ImpliedOutlives> &implied_by(Adt &a);
    bool is_finding_implied() const
    {
        return implied_round != 0;
    }
    static Environment environment_of_adt(Type *adt);
    Type *field_type(Type *adt, const Variant &v, uint32_t i);
    Type *placed_type(Type *adt, const Variant &v, uint32_t i);
    const Layout &layout_of(Type *t);
    /* whether they have one size whatever the parameters in them are */
    bool may_transmute(Type *from, Type *to, const Module &in);
    bool is_laying_out() const
    {
        return layout_depth != 0;
    }
    /* what a body's opaque type is is being found */
    bool is_checking_apart() const
    {
        return revealing != 0;
    }
    /* a coroutine's body is made only to find the size of one */
    bool is_assuming_layout() const
    {
        return first_assumed.has_value();
    }
    void no_field(const Expression &e, Type *t);
    void refuse_type(const Path &path);
    void no_field_of_variant(const Expression &e, const Type &t, bool is_there);
    /* what offset_of! is; what is wrong with it is reported */
    /* parts: gets the types of the fields on the way */
    /* the field of t that e's i-th part names, in an enum with the variant
       before it: i is the field's then; false, reported: it has none */
    bool find_field(Type *t, const FieldOffset &e, const Environment &in,
                    uint32_t &i, uint32_t &variant, uint32_t &field);
    uint64_t offset_of(const FieldOffset &e, const Environment &in,
                       OwnedArray<Type *> *parts = nullptr);
    /* a type without a finite size was reported: layouts are not to be used */
    bool has_infinite_type = false;
    /* layout_of was asked for a packed type (see
       FunctionLowering::alignment) */
    bool meets_packed = false;
    /* the enum's discriminants numbered and its tag chosen */
    void number_variants(Adt &a);
    bool number_after(const Adt &a, const Variant &v, const Type &number,
                      int64_t &next);
    void number_wide(Adt &a, Variant &v, Type *number);
    /* the discriminant of a's variant v, as `number` */
    Evaluation number_of_variant(Adt &a, uint32_t v, Type *number, Bits &bits);
    static Type *number_of(const Adt &a, TypeTable &types);
    /* an enum whose variants have no fields: kept as its tag alone */
    static bool is_plain_enum(const Type &t);

    /* ---- traits ---- */
    /* the trait for self, its arguments the ones it has by default, or not
       known */
    TraitRef standard_ref(const Trait &t, Type *self);
    TraitRef open_ref(const Trait &t, Type *self);
    /* the trait a bound or an impl names.  infers: arguments that are left out
       are to be found, not the default ones.  None: reported */
    /* what the `where` predicates of a scope say of self */
    void predicate_bounds(GenericScope &of, Type *self, const Trait &wanted,
                          OwnedArray<Bound *> &out);
    void collect_bounds(const Bound &from, const Trait &wanted,
                        OwnedArray<Bound *> &out);
    void collect_bounds(const List<Path *> &paths, Type *self,
                        const Environment &in, const Trait &wanted,
                        OwnedArray<Bound *> &out);
    TraitRef convert_trait(const Path &path, Type *self, const Environment &in,
                           bool infers);
    /* the supertrait of `of` that its declaration names */
    TraitRef super_ref(const TraitRef &of, const Path &super);
    /* the type an impl is for, its arguments in `in` */
    Type *self_of(Impl &i, const Environment &in);
    /* the function of t for self */
    /* t's function of the name, as self's */
    Type *method_named(const Trait &t, const char *name, Type *self);
    Type *method_of(const Trait &t, uint32_t at, Type *self);

    /* commits: what the only match finds of unknown parts stays found */
    Match satisfies(const TraitRef &wanted, bool commits);
    bool is_uninhabited(Type *t, uint32_t level); /* layout.cpp */
    bool may_be_filled(Type *t, uint8_t byte);
    bool may_be_address(Type *to, uint8_t byte);
    /* ---- field-types.cpp ---- */
    /* the type that stands for the field e names: field_of!(T, a) */
    Type *converted_field(const FieldOffset &e, const Environment &in);
    /* t: Field, one whose place and size are known */
    Match satisfies_field(Type &t);
    /* its Base or Type */
    Type *type_of_field(Type &t, Name name);
    uint64_t offset_of_field(Type &t);
    Trait *reborrow_trait = nullptr;
    Trait *share_trait = nullptr; /* CoerceShared */
    /* ---- unsize.cpp ---- */
    /* no field of struct t but the last names its type parameter i: a change
       of it is one of the last field alone */
    bool only_in_tail(const Type &t, uint32_t i);
    /* from: Unsize<to>: an array as a slice, a value as an object, or a struct
       that ends in one as the same that ends in the other */
    Match unsizes(Type *from, Type *to, bool commits);
    Match is_sized(Type *t);
    /* `where [u8]: Sized` */
    bool is_said_sized(Type *t)
    {
        return satisfies(t, *sized_trait);
    }
    bool satisfies(Type *t, const Trait &trait)
    {
        return satisfies(standard_ref(trait, t), false) != Match::None;
    }
    Match find_impl(const TraitRef &wanted, bool commits, FoundImpl &out);
    Match find_known_impl(const TraitRef &wanted, bool commits, FoundImpl &out);
    /* a type may have the trait by both impls */
    bool overlaps(Impl &a, Impl &b);
    bool is_result_known(const Type &definition, const Type &result) const;
    bool are_of_same(Impl &a, Impl &b);
    bool differ_in_binders(Impl &a, Impl &b);
    void refuse_binder_twins(const Impl &i);
    bool may_overlap(Impl &a, Impl &b);
    bool is_knowable(const TraitRef &wanted) const;
    bool is_refused(const TraitRef &wanted)
    {
        return has_refusal(wanted, false);
    }
    bool has_refusal(const TraitRef &wanted, bool is_reserved);
    Match satisfies_unknown(const TraitRef &wanted);
    /* ... up to one that is own's, if that is given */
    Type *inside_fundamental(Type *t, const Module *own = nullptr) const;
    bool is_same_header(Impl &a, Impl &b);
    bool is_part_of(Impl &a, Impl &b);
    void add_implied(const List<Predicate> &all, Type *self,
                     const Environment &in, bool only_marked,
                     const Trait &wanted, OwnedArray<Bound *> &out);
    const Implying *implying = nullptr;
    void implied_bounds(Type *self, const Trait &wanted,
                        OwnedArray<Bound *> &out);
    /* asking whether a type has a trait took more steps than are allowed:
       reported, and what is found from then on is not to be used */
    bool has_overflowed = false;
    bool is_endless(const TraitRef &wanted);
    bool grows(const TraitRef &wanted);
    bool is_bound(const TraitRef &wanted);
    void refuse_endless(Location at, std::string_view what);
    /* what a bound asks that several impls may answer; no trait: nothing */
    OpenQuestion undecided(const Generics &generics, uint32_t first,
                           const Environment &in, uint32_t nested = 0);
    OpenQuestion undecided(const Path &bound, Type *of, const Environment &in,
                           uint32_t nested);
    OpenQuestion undecided(const TraitRef &asked, uint32_t nested);
    /* whether a bound of the generics does not hold, whose arguments are
       in.arguments from the first-th on: the first such, if it is `missing`;
       what the bounds say of unknown arguments is found */
    /* of has the trait super above it */
    bool is_below(const Trait &of, const Trait &super) const;
    bool fails(const Generics &generics, uint32_t first, const Environment &in,
               Unmet &missing);
    /* ... all of them */
    void failing(const Generics &generics, uint32_t first,
                 const Environment &in, OwnedArray<Unmet> &out);
    void find_failing(const Generics &generics, uint32_t first,
                      const Environment &in, bool only_one,
                      OwnedArray<Unmet> &out);
    bool bound_holds(const Path &bound, Type *of, const Environment &in,
                     Unmet &missing);
    bool is_copy(Type *t)
    {
        return satisfies(t, *copy_trait);
    }
    /* an impl of no trait, for t */
    bool match_self(Impl &i, Type *t, List<Type *> &arguments);
    /* (impl-index.cpp) */
    static uint64_t head_of(const Type &t);
    static bool may_be_for_head(ImplEntry &entry, uint64_t head);
    /* the functions of a name, the oldest first */
    struct ImplEntries {
        List<ImplEntry> room;
        uint32_t count = 0;
        List<ImplEntry> all() const
        {
            return {.items = room.items, .count = count};
        }
    };
    struct Methods {
        ImplEntries of_impls, of_traits;
        bool has_wrapped = false; /* one is_wrapped() */
        const Function *newest = nullptr;
    };
    const Methods &methods_named(Name name);

    /* ---- trait objects (objects.cpp) ---- */
    /* the types of the trait and its supertraits that `dyn` names */
    List<ObjectType> object_types(const Trait &of);
    /* the trait whose type of::name is: of, or its one supertrait that has
       one; null: none, or several */
    const Trait *type_owner(const Trait &of, Name name);
    /* the trait `wanted` as the object's type has it; none: it has not */
    void traits_meant(const Trait &t, OwnedArray<const Trait *> &autos,
                      uint32_t &others);
    TraitRef object_ref(Type *object, const Trait &wanted);
    bool is_through_table(const Type &definition);
    bool object_has(const Type &object, const Trait &wanted);
    void blame(const Trait &trait, const Type *t, Type *part, bool is_whole);
    bool keeps_only(const TraitRef &wanted, Type *t);
    /* what `of`::name is, of one of its supertraits */
    Type *object_type(Type &object, const TraitRef &of, Name name);
    /* the trait of a type that an object of `from` names */
    TraitRef owner_of(const TraitRef &from, const ObjectType &which);
    bool is_same_instance(const TraitRef &a, const TraitRef &b);
    /* the object's type as one of the supertrait; null: it is none */
    Type *object_of_super(Type &object, const TraitRef &super);
    /* its trait as the type `self` has it */
    TraitRef principal_of(const Type &object, Type *self);
    /* from, or its supertrait `wanted` */
    TraitRef super_named(const TraitRef &from, const Trait &wanted);
    /* the functions in its table, as those of self */
    void object_functions(const TraitRef &of, OwnedArray<Type *> &out);
    /* the supertraits, whose tables it has behind the functions */
    void add_supers(const TraitRef &from, OwnedArray<TraitRef> &out);
    void object_supers(Type *object, OwnedArray<TraitRef> &out);

    /* ---- constants ---- */
    /* an integer, bool or char constant's bits */
    /* the part of the checked e that is reached and overflows, or null */
    const Expression *overflowing(const Expression *e, const Environment &in);
    bool is_past_end(const Expression &e, const Environment &in);
    Evaluation evaluate(const Expression &e, Type *type, const Environment &in,
                        Bits &bits);
    /* the constant or static a path names, or null */
    /* ... whatever it calls: by running it (evaluate.cpp).  An error in it
       is reported, and its value is Done */
    Evaluation evaluate_constant(Constant &c, Bits &bits);
    /* the pattern that the value of a constant of type t is: of c, or of the
       impl's that definition names.  null: it has none, or a part that no
       pattern has */
    Pattern *constant_pattern(Constant *c, Type *definition, Type *t,
                              Location at);
    Evaluation evaluate_whole(Expression &e, Type *type, const Environment &in,
                              Bits &bits);
    /* what runs them; null: nothing does */
    CrateLowering *lowering = nullptr;
    Adt *enum_of_path(const Expression &e, uint32_t &variant);
    Constant *constant_of_path(const Path &path);
    /* T::NAME, for a path to one or a type and its name; false: none */
    bool associated_constant(const Path &path, const Environment &in,
                             AssociatedConstant &out);
    bool associated_constant(Type *of, const PathSegment &s,
                             const Environment &in, AssociatedConstant &out);
    /* the value of the constant that definition, a trait's or an impl's, is
       the function of */
    Evaluation evaluate_associated(Type *definition, Bits &bits);
    /* where a constant's type and value are written */
    Environment environment_of(const Constant &c);
    /* an array's length */
    Type *length_of(Expression &e, const Environment &in)
    {
        return constant_of(e, types.usize, in);
    }
    /* ... in [x; e] */
    Type *repeat_of(Expression &e, const Environment &asked);
    /* whether e names a const parameter, or Self with one */
    bool names_constant(const Expression &e, const Environment &in) const;
    /* e as a const parameter's argument, whose type is `of` */
    static bool is_direct(const Expression &e);
    bool is_stated_as(const Expression &e, Type *of, const Environment &in);
    Type *constant_of(Expression &e, Type *of, const Environment &asked);
    /* what constant_of() has found for one in which no parameter may be: it is
       the same wherever it is asked for.  Else an impl's header with one would
       run it for each type that the impl is held against */
    struct ConstantFound {
        const Type *of;
        Type *value;
    };
    OwnedMap<const Expression *, ConstantFound> constants_found;
    OwnedMap<const Path *, Expression *> values_named;
    Expression &value_named(const TypeSyntax &syntax);
    /* whether what was evaluated names a parameter that is not known */
    bool uses_parameter = false;
    bool is_generic(const Expression &e, const Environment &in,
                    bool open) const;
    Type *constant_definition(Function *f, List<Type *> outer,
                              const PathSegment &s, const Environment &in);
    Type *generic_constant(const Path &path, const Environment &in);
    Type *constant_from(const TypeSyntax &syntax, Type *of,
                        const Environment &in);
    TraitRef constant_owner(const TraitRef &from, Name name, Constant *&out);
    bool constant_is(const TraitRef &of, const Constant &c,
                     const TypeBinding &binding, const Environment &in);
    /* ---- the impls that may be for a type (impl-index.cpp) ---- */

    struct TraitImpls {
        ImplEntries impls;
        const Impl *newest = nullptr;
    };
    OwnedMap<const Trait *, TraitImpls> impls_by_trait;
    OwnedMap<uint32_t, Methods> methods_by_name;
    static uint64_t head_of(const Impl &i);
    void add_entries(ImplEntries &to, const OwnedArray<ImplEntry> &made);
    List<ImplEntry> impls_of(const Trait &trait);

    void find_forms(Impl &i, const Environment &in);
    void make_forms(Impl &i);
    static bool may_be_header(const Impl &i, const TraitRef &wanted);
    bool may_forms_meet(Impl &a, Impl &b);
    bool match_header(Impl &i, const TraitRef &wanted, Environment &in);
    /* a type's constant was of a parameter that is not known yet */
    bool has_open_constants = false;
    /* a const parameter's type; unknown where that is of other parameters */
    Type *constant_kind(const Generic &g);
    /* ... of those `before` it among `of`; null: it is of none */
    Type *constant_kind(const Generic &g, const List<Generic> &of,
                        const List<Type *> &before);
    /* ... where that is no number; null: it is refused */
    Type *constant_of_parts(Expression &e, Type *of, const Environment &in);
    Type *constant_type(Name name, const Environment &in);
    /* what stands for the const parameter that path names, or null */
    Type *constant_parameter(const Path &path, const Environment &in);
    /* syntax as the argument for g */
    Type *convert_argument(const TypeSyntax &syntax, const Generic &g,
                           const Environment &in, Type *kind = nullptr);
    Type *constant_type(Constant &c);
    /* u8::MAX: the number a type calls name, its bits or its value */
    bool known_number(Type *of, Name name, Type *&type, Bits &bits,
                      double &floating);

    bool has_destructor(Type *t);
    bool is_lang(const Type &t, const char *name) const;
    bool needs_drop(Type *t);
    /* t, or a part of it that is not behind a pointer, implements AsyncDrop or
       is a future of an async body: such a body waits for its destructor */
    bool awaits_drop(Type *t);
    /* the body of a coroutine waits for destructors: it is in a crate with the
       feature, or async_drop_in_place()'s */
    bool awaits_drops(const ClosureType &coroutine) const;
    bool is_drop_in_place(const ClosureType &coroutine) const;
    /* ... of some parameters it may have */
    bool may_need_drop(Type *t, uint32_t level = 0);
    /* ... of those of the function that is checked: any, or an instance's */
    bool is_dropped(Type *t);
    bool drops_endlessly(Type *t, uint32_t level = 0);
    /* whether that of every value does something, so far as the type tells */
    bool always_drops(Type *t);
    /* async_drop_in_place(); null: the library has none */
    Function *async_drop = nullptr;
    bool is_box(const Type &t) const
    {
        return box && t.adt == box;
    }
    /* core's Box, and what gives its memory back; null: alloc is not there */
    Adt *box = nullptr;
    /* a C string literal's; null without the library's files */
    Adt *c_string = nullptr;
    Function *box_free = nullptr, *box_allocate = nullptr;
    /* a pointer to a `from`, in a struct that can be made one to a `to` */
    bool takes_value(const Function &f) const;
    bool is_wrapped(const Function &f) const;
    Type *unsized_tail(Type *t);
    void reach_tails(Type *&from, Type *&to);
    SignatureTypes callable_signature(Type *definition);
    bool is_coercible(const Type &t) const;
    Type *box_of(Type *content);
    const Trait *coerce_trait = nullptr;
    const Trait *unsize_trait = nullptr;
    /* the expression that is being lowered, for what a layout is refused */
    Location working_at;
    bool works_on_constant = false;
    /* no value is made: a type may be too big */
    bool wants_shapes = false;
    /* one refusal is enough for a body */
    bool has_refused_size = false;
    /* the numbers that nothing decides are about to be taken as f64 */
    bool prefers_single = false;
    void refuse_size(Type &t);
    void check_lanes(Type &t, const Layout &made);
    /* a value of type t is written at `at` */
    void require_layout(Type *t, Location at)
    {
        working_at = at;
        layout_of(t);
    }
    /* where the evaluation that was an Overflow last failed */
    Location failed_at;
    /* ... for its report, once; `whole`: what was evaluated */
    Location failure_place(Location whole);
    /* whether a shared reference to a t may change it */
    bool has_cell(Type *t);
    Match is_transmutable(const TraitRef &wanted);
    bool parts_need_drop(Type *t);

    Trait *copy_trait = nullptr, *equal_trait = nullptr, *total_trait = nullptr,
          *order_trait = nullptr, *compare_trait = nullptr,
          *clone_trait = nullptr, *debug_trait = nullptr,
          *display_trait = nullptr, *iterator_trait = nullptr,
          *sized_trait = nullptr, *call_trait = nullptr,
          *call_mutable_trait = nullptr, *call_shared_trait = nullptr;
    /* null: the library has none */
    Trait *into_iterator_trait = nullptr, *try_trait = nullptr,
          *from_trait = nullptr, *discriminant_trait = nullptr,
          *pointee_trait = nullptr, *library_receiver_trait = nullptr,
          *receiver_trait = nullptr, *dereference_trait = nullptr,
          *dereference_mutable_trait = nullptr, *drop_trait = nullptr,
          *async_drop_trait = nullptr, *destruct_trait = nullptr,
          *index_trait = nullptr, *index_mutable_trait = nullptr,
          *future_trait = nullptr, *into_future_trait = nullptr,
          *async_iterator_trait = nullptr, *fused_iterator_trait = nullptr,
          *coroutine_trait = nullptr, *unpin_trait = nullptr,
          *sync_trait = nullptr;
    /* AsyncFn, AsyncFnMut and AsyncFnOnce, by Use */
    std::array<Trait *, 3> async_calls{};
    /* the coroutine that a call which takes the async closure makes: it has
       what the other calls' borrow from the closure.  The same as theirs, if
       that is nothing */
    Type *once_made(Type *closure);
    List<Capture> captures_of_once(const Type *closure,
                                   const ClosureType &made);
    bool is_resuming(const Type &definition) const;
    /* the trait of an operator, by Operator, and of the one that assigns */
    static constexpr size_t operator_count = 10;
    std::array<Trait *, operator_count> operators{}, assigning{};
    Trait *negate_trait = nullptr, *not_trait = nullptr;

    /* why an auto trait was not found last: the innermost coroutine that has
       what is without it, and which type of its own that is or is in */
    struct Refused {
        const Trait *trait = nullptr;
        const Type *coroutine = nullptr;
        Type *part = nullptr;
        bool is_whole = false;
    };
    Refused refused;
    /* what was asked of coroutines before it was known what they keep.  at:
       none, until the checker says where it matters */
    struct KeptQuestion {
        TraitRef trait;
        Location at;
        bool is_placed = false;
    };
    OwnedArray<KeptQuestion> kept_questions;

    /* where it is asked for: the associated types with parameters of their own
       that a type is written with */
    struct WrittenAlias {
        Location at;
        const Generics *generics = nullptr; /* its own */
        uint32_t first = 0;                 /* of in.arguments */
        Environment in;
    };
    OwnedArray<WrittenAlias> *written_aliases = nullptr;

    /* not resolved yet */
    OwnedArray<Projection> projections;
    OwnedArray<OpenConstant> open_constants;
    /* `result`, if from is known enough by now: One; null: no such type */
    void take_arguments(const Projection &p);
    Match project(const TraitRef &from, const Associated &named, Type *&result);
    /* the types that are converted one for another's, the last first: one that
       asks for itself has no end */
    struct Projecting {
        const TypeSyntax *is = nullptr;
        TraitRef from;
        const Projecting *next = nullptr;
    };
    const Projecting *projecting = nullptr;
    /* the types' constants whose values are being found, the last first */
    struct Finding {
        const Expression *e = nullptr;
        List<Type *> arguments;
        const Finding *next = nullptr;
    };
    const Finding *finding = nullptr;
    uint32_t settling_depth = 0;  /* the Projection's that is settled */
    bool ends_projecting = false; /* too many: all of them end */
    /* what `is` means for that trait of its types; null: in itself */
    void refuse_itself(Location at, const TraitRef &of, Name name);
    /* ... is noted, but no error */
    bool allows_itself = false, has_met_itself = false;
    Type *projected_as(const TypeSyntax &is, const Environment &in,
                       const TraitRef &from);
    Match project_itself(const TraitRef &from, const Associated &named,
                         Type *&result);
    bool compares_parts(const Type &t) const;
    Match satisfies_itself(const TraitRef &wanted, bool commits);
    void gate_notation(const Module &in, const Trait &t, const PathSegment &s);
    /* ---- auto traits (auto-traits.cpp) ---- */
    Match satisfies_auto(const TraitRef &wanted, bool commits);
    Match search_auto(const TraitRef &wanted, Type *t, bool commits);
    bool is_header_of(Impl &i, const TraitRef &wanted);
    Type *written_field_type(Type *t, const Variant &v, uint32_t i);
    bool made_of(const TraitRef &wanted, Type *t);
    Type *seen_through(Type *t);
    /* the questions whose answers are being looked for, and those that are
       true if they are */
    struct Asking {
        const Trait *trait = nullptr;
        const Type *type = nullptr;
    };
    OwnedArray<Asking> asking;
    /* ... and those of types with unknowns, resolved, whose impls are */
    OwnedArray<TraitRef> open_searches;
    bool is_searched(const TraitRef &wanted) const;
    Match match_object(const TraitRef &wanted, Type *self, bool commits,
                       const Bound *&by);
    Match match_concrete(const TraitRef &wanted, bool commits,
                         const Bound *&by);
    /* match_bounds looks at the bounds that name no parameter only */
    bool takes_concrete = false;

  private:
    /* one more trait's constant that may be meant; two are an error */
    void add_candidate(const Constant &c, const TraitRef &from,
                       const PathSegment &s, const Environment &in,
                       OwnedArray<const Trait *> &found,
                       AssociatedConstant &out);
    /* the unsized last field of the struct t, or null */
    Type *converted(const TypeSyntax &syntax, const Environment &in);
    Type *bare_object(const TypeSyntax &syntax, const Environment &in);
    Type *converted_object(const TypeSyntax &syntax, const Environment &in);
    Type *bound_by_super(const TraitRef &from, const ObjectType &which,
                         const TraitRef &owner);
    bool is_dispatched(const Function &f);
    bool is_hidden(Name name, const Environment &in) const;
    Type *type_of_segment(const PathSegment &s, const Environment &in);
    Type *type_of_item(const Definitions &d, const PathSegment &s,
                       const Environment &in);
    /* the type of a bounded type's trait: what a bound says it is, or a
       parameter of its own */
    Type *bounded_type(const Bound &by, const Associated &named);
    bool is_binding_of(const TypeBinding &binding, const Bound &of,
                       const Associated &named);
    bool find_implied(Adt &a);
    /* the types that a walk has been to */
    OwnedArray<Adt *> implied_types;
    uint32_t implied_round = 0, implied_rounds = 0;
    bool implied_changed = false;
    /* an inherent impl's type (inherent_associated_types), or null */
    Type *inherent_type(Type *of, const PathSegment &s, const Environment &in);
    /* f's generics behind those of what it is in */
    bool is_transparent(const List<Path *> &bounds) const;
    /* the bound says something of a parameter: any other is true or not
       whatever the function is called with, and decides nothing in it */
    bool names_parameter(const Bound &bound);
    /* one more trait that declares T::name; two are ambiguous */
    void add_declaring(TraitRef &found, const TraitRef &own,
                       bool &is_ambiguous);
    bool parts_satisfy(Type *t, const Trait &trait, uint32_t derive);
    Match is_callable(const TraitRef &wanted, bool commits);
    bool is_said_constant(const Bound &bound, const Type &self, Constness in);
    bool is_derived_constant(const TraitRef &wanted, Constness in,
                             Unmet &missing);
    bool is_derived_as(uint32_t flag, const Trait &trait) const;
    bool is_constant_call(Type *f, Constness in, Unmet &missing);
    bool is_constant_callable(const TraitRef &wanted, const Type &t,
                              Constness in, Unmet &missing);
    bool is_constant_impl(const TraitRef &wanted, Constness in, Unmet &missing);
    bool is_resumed_by(const Type &t, const Trait &trait) const;
    Match match_resumed(const TraitRef &wanted, bool commits);
    Match is_async_callable(const TraitRef &wanted, bool commits);
    Type *async_result(const TraitRef &from, Name name);
    TraitRef plain_call(const TraitRef &wanted) const;
    TraitRef with_self(const TraitRef &of, Type *self);
    bool match_impl(Impl &i, const TraitRef &wanted, List<Type *> &arguments);
    /* from, or the supertrait of it that declares the type */
    bool check_apart(Type *of, Constant *constant);
    bool mentions(const List<Path *> &bounds, const Function &alias,
                  uint32_t level) const;
    bool mentions(const TypeSyntax &t, const Function &alias,
                  uint32_t level) const;
    static Function *function_around(const Function &alias);
    Type *definer_instance(Function &f, const Type &alias);
    void define_alias(const Type &alias);
    Type *implemented_result(const Type &opaque, Type *of, Type *own);
    Type *undecided(const Function &f);
    List<Type *> complete(const Trait &t, OwnedArray<Type *> &arguments,
                          bool uses_defaults);
    Layout *laid_out(Type *t);
    void lay_out_coroutine(Type *t, const List<FieldLayout> &captures,
                           Layout &made);
    Niche niche_of_scalar(const Adt &a, Type *field);
    Niche niche_among(const FieldLayout *fields, size_t count, bool last);
    Niche niche_of(Type *t, const Layout &layout);
    bool fill_niche(Type *t, Layout &made,
                    OwnedArray<List<FieldLayout>> &variants);
    /* how a struct's or a variant's fields are placed */
    struct Placing {
        FieldOrder order = FieldOrder::AlignedFirst;
        uint64_t from = 0;        /* a tag's size */
        uint32_t packed = 0;      /* as a Layout's */
        uint32_t least_align = 1; /* #[repr(align)] */
    };
    struct Placed {
        uint64_t end = 0;
        uint32_t align = 1;
        /* that of the first field that takes room, by its offset */
        uint32_t first_align = 0;
        bool is_at_end = false; /* as a Layout's */
    };
    Placed place_fields(OwnedArray<FieldLayout> &fields, const Placing &how);
    void place_whole(OwnedArray<FieldLayout> &fields, const Placing &how,
                     Layout &made);
    Placed place_once(OwnedArray<FieldLayout> &fields, const Placing &how,
                      bool at_end);
    void order_fields(const OwnedArray<FieldLayout> &fields, const Placing &how,
                      bool at_end, OwnedArray<uint32_t> &out);
    bool has_no_value(Type *t, const Variant &v, uint32_t level = 0);
    bool is_absent(Type *t, const Variant &v);
    Niche tag_values(Type *t, codegen::gen::Scalar stored);
    bool is_single(Type *t, uint32_t &present);
    static bool may_lose_size(const Adt &a);
    Type *stated_type(const Expression &e, const Environment &in);
    Type *stated_by_kind(const Expression &e, const Environment &in);
    class Suspended;
    /* what a function without parameters returns */
    Evaluation evaluate_call(Type *definition, Type *type, Bits &bits);
    Evaluation run_associated(Type *own, Type *type, Bits &bits);
    Evaluation evaluate_binary(const Expression &e, Type *type,
                               const Environment &in, Bits &bits);
    /* the impl being matched names a type that is not there */
    bool names_missing = false;
    /* evaluate() met a const parameter */

    uint32_t matching = 0, matches_made = 0; /* match_impl's */
    /* how often it gave up, being too deep */
    uint32_t matches_cut = 0;
    /* find_impl's answers of types that are known, while the outermost
       match_impl runs: B: Iterator<Item = A::Item> asks for A twice, which
       doubles the work at each level of a type */
    struct Answer {
        bool is_erased = false; /* what it was asked in */
        uint32_t serial = 0;    /* the outermost match_impl it is of */
        const GenericScope *scope = nullptr;
        const Trait *trait = nullptr;
        List<Type *> wanted;
        List<Type *> open; /* what closures in it take and give */
        Match match = Match::None;
        FoundImpl found;
    };
    std::array<Answer, 256> answers = {};
    uint32_t answers_serial = 1;
    Answer *answer_for(const TraitRef &wanted, OwnedArray<Type *> &open);
    bool is_answered(Type *t, uint32_t first_newer,
                     const OwnedArray<Type *> &open);
    List<MatchedImpl> more_general(const OwnedArray<MatchedImpl> &found,
                                   const Impl &only);
    Match search_impls(const TraitRef &wanted, bool commits, FoundImpl &out);
    Match search_among(const TraitRef &wanted, bool commits, FoundImpl &out);
    /* overflow.cpp: a question that is asked again, to see whether it ends */
    struct Retrace {
        struct Step {
            TraitRef wanted;
            /* one impl alone may be meant, here and in all before it */
            bool is_only = false;
        };
        OwnedArray<Step> steps;
        bool is_endless = false;
        bool asks_growth = false; /* a circle does not count */
        uint32_t asked = 0;       /* all the steps there were */
    };
    Retrace *retraced = nullptr;
    uint32_t count_headers(const TraitRef &wanted);
    bool begin_step(const TraitRef &wanted);
    void end_step();
    uint32_t revealing = 0; /* the checks hidden_type is in the middle of */
    static constexpr uint32_t deepest_constant = 200;
    uint32_t depth = 0, layout_depth = 0, tail_depth = 0, drop_depth = 0;
    /* of what is being laid out: Layout::too_big */
    Type *part_too_big = nullptr;
    /* ... of satisfies() and projected() */
    uint32_t question_depth = 0, projection_depth = 0;
    /* the coroutines whose bodies are being made, one for another's */
    struct OpenCoroutine {
        const Type *type = nullptr;
        /* its body asked for it itself; how much was laid out by then */
        Layout *assumed = nullptr;
        bool is_found = false; /* ... which it is in fact */
        size_t laid = 0, tables = 0;
    };
    OwnedArray<OpenCoroutine> open_coroutines;
    OwnedArray<Type *> laid; /* ... and what is laid out meanwhile */
    /* the first of them of which something wrong is assumed */
    std::optional<size_t> first_assumed;
    const Layout &assumed_layout(const Type &t);
    Layout *coroutine_layout(Type *t);
};

/* whether the type is written with `name`, or a path that starts with it */
bool names_type(const TypeSyntax &syntax, Name name);
/* whether syntax names Self, or a type of it */
bool names_self(Unit &unit, const TypeSyntax &syntax);
/* whether t is of the crate */
bool is_own_type(const Type &t, const Module &root);
/* a number, bool, char, pointer or function */
bool is_primitive(const Type &t);

/* where e begins: its leftmost part's place */
Location first_place(const Expression &e);

/* a `&mut` that is wanted as a `&` or a `*const` */
bool is_adjusted_to_shared(const Expression &e);

} // namespace rust
#endif
