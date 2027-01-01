/*
 * regions.h: the lifetimes in the types of one body, for its loans (loans.cpp).
 *
 * A Type has no lifetimes: &'a u8 and &'b u8 are one type.  Here a type goes
 * with a list of regions, one for each place in it that has a lifetime, in the
 * order they are written: a reference's, then those of what it refers to; a
 * struct's own, then those of its arguments.  How many a type has is a matter of
 * the type alone, so that the regions of a part of it are a part of the list.
 *
 * A region is a number of the RegionTable: 'static, a lifetime of the function's
 * own signature, or one that is to be found.  `constraints` says which has to
 * outlive which.
 *
 * What has a binder, a fn pointer and a `dyn A`, has the binder itself as the last
 * one: a number of the same kind as the lifetimes that it binds.  Where it is not
 * known which of the others are bound it is a region as any other, or 0.
 *
 * What is not understood gets regions of its own, which nothing
 * is said of: that loses an error, and never makes one.
 */
#ifndef VCC_FRONTEND_RUST_REGIONS_H
#define VCC_FRONTEND_RUST_REGIONS_H

#include "program.h"

namespace rust
{

inline constexpr uint32_t static_region = 1;
/* a lifetime of a `for<'a>`: the binder's, whatever is meant by it */
inline constexpr uint32_t bound_region = 1u << 31;

struct RegionType {
    Type *type = nullptr;
    List<uint32_t> regions;

    /* from the first-th region on, as many as `of` has */
    RegionType part(uint32_t first, Type *of, uint32_t count) const
    {
        return {.type = of,
                .regions = {.items = regions.items + first, .count = count}};
    }
};

struct RegionName {
    Name name;
    uint32_t region = 0;
};

/* what the names in a type's syntax are, beside the Environment */
struct RegionScope {
    Environment in;
    List<RegionName> names;
    List<RegionType> arguments; /* of in.arguments */
    RegionType self;
    const RegionScope *outer = nullptr; /* a binder is inside of */
    /* a lifetime that is left out: this one; 0: a new one each */
    uint32_t left_out = 0;
    /* ... or a new one of this binder */
    uint32_t left_out_by = 0;
    /* that of `dyn A` where it is not written.  0: a new one */
    uint32_t object = static_region;
    bool is_body = false;
    /* `type A<'a> = impl B`: which has all of its lifetimes */
    bool is_alias = false;
};

struct Region {
    enum class Kind : uint8_t {
        Found,  /* by what is asked of it */
        Static, /* 'static */
        Named,  /* one of the signature's */
        /* what a type parameter's values may hold, as T: 'a is said of it */
        Parameter,
        Result, /* what an `impl A` that the function returns may hold */
        /* any at all: a `for<'a>`'s that a type is used as */
        Placeholder
    };
    Kind kind = Kind::Found;
    Name name;
    /* Named: the first parameter whose type has it, from 1 */
    uint32_t parameter = 0;
    bool is_in_result = false;
    Type *type = nullptr; /* Parameter: which */
    /* Placeholder: the trait whose bound has the `for<'a>`; null: a type has */
    const Trait *of = nullptr;
    /* Found: of a type that has been found to be that of a value, where this is
       the binder's or a lifetime that it binds; 0: it is not */
    uint32_t as = 0;
};

/* why one region outlives another */
enum class Cause : uint8_t {
    Other,
    Usage, /* a cast, an operand of an aggregate, a `let` */
    Return,
    Opaque,
    Argument,
    Assignment
};

struct RegionConstraint {
    uint32_t longer = 0, shorter = 0;
    Location at;
    Cause cause = Cause::Other;
};

/* how a type changes with a part of it */
namespace variance
{
inline constexpr uint8_t Covariant = 1, Contravariant = 2, Invariant = 3;
} // namespace variance

/* a trait with what it is given */
struct RegionTrait {
    const Trait *of = nullptr;
    List<uint32_t> lifetimes;
    List<RegionType> arguments; /* without Self */
};

struct RegionSignature {
    const Function *of = nullptr;
    List<RegionType> parameters;
    RegionType result;
    RegionScope scope;
};

/* what can be called: the regions are those of the parameters and the result, one
   after the other, and their binder */
struct CalledTypes {
    List<Type *> parameters;
    Type *result = nullptr; /* null: it is none */
    List<uint32_t> regions;
    bool is_unsure = false;
};

/* an `of` that has become a `dyn A`, `to`.  from a `dyn A`: a pointer's cast */
struct RegionCoercion {
    RegionType of, to;
    Location at;
};

/* what a closure takes and gives.  the lifetimes that a call of it chooses are
   bound_region's, the others are found with those of the body around it */
struct ClosureRegions {
    const ClosureType *of = nullptr;
    List<RegionType> parameters;
    RegionType result;
    /* what binds them; 0: not all of its types are known to say so */
    uint32_t binder = 0;
    /* ... which it would have: what is written in it is bound by that */
    uint32_t own_binder = 0;
    /* ... and it was written for what does say so */
    bool is_unsure = false;
};

/* [A; 0] */
bool has_no_element(const Type &t);

class RegionTable
{
  public:
    explicit RegionTable(Program &of);

    /* how many regions a t has */
    uint32_t count_of(Type *t);
    uint32_t fresh(Region::Kind kind = Region::Kind::Found, Name name = {});
    RegionType fresh(Type *t);
    RegionType callable(Type *t);
    void add_callable(Type *t, OwnedArray<uint32_t> &out);
    /* syntax, which is known to be `actual` */
    RegionType convert(const TypeSyntax &syntax, Type *actual,
                       const RegionScope &in);
    /* ... an argument of a trait: which is it for */
    RegionType convert_argument(const Trait &of, uint32_t which,
                                const OwnedArray<uint32_t> &lifetimes,
                                const TypeSyntax &syntax, Type *actual,
                                const RegionScope &in);
    /* ... the i-th field of of's variant v, which is a t */
    RegionType field(const RegionType &of, const Variant &v, uint32_t i,
                     Type *t);
    /* a t with 'static everywhere */
    RegionType fixed(Type *t);
    /* a and b, of one type, are not for<'a> of the same places: for no
       lifetimes are they equal */
    bool is_other_binder(const RegionType &a, const RegionType &b) const;
    /* a fn pointer with new regions for its binder's */
    RegionType instance(const RegionType &of);
    /* `item` is what an iterator `of` gives */
    void items(const RegionType &of, const RegionType &item, Location at);
    /* what a reference, a pointer or a Box leads to, a t */
    RegionType target(const RegionType &of, Type *t);
    /* an array's or slice's element; a slice of it has all */
    RegionType element(const RegionType &of);
    RegionType argument(const RegionType &of, uint32_t i);

    /* a value that is `from` is used as a `to` */
    void relate(const RegionType &from, const RegionType &to, Location at,
                Cause cause);
    void outlives(uint32_t longer, uint32_t shorter, Location at, Cause cause);
    /* each region of `of` does */
    void outlives(const RegionType &of, uint32_t shorter, Location at,
                  Cause cause);

    /* an item's own names: `in` has its Environment.  its bounds are known */
    void open(RegionScope &in, const Generics &all);
    /* what `all`, whose names are those of `in`, says holds */
    void know(const Generics &all, const RegionScope &in);
    /* ... has to hold, of lifetimes */
    void require_known(const Generics &all, const RegionScope &in);
    /* ... and those of a type in it, `type A<'a> where Self: 'a` */
    void open_type(RegionScope &in, const Alias &a);
    /* a value of the type is there as long as `shorter`, for an item at `at` */
    void require_outlives(const RegionType &of, uint32_t shorter, Location at)
    {
        outlives(of, shorter, at, Cause::Argument);
    }
    /* ... as `t: 'a + 'b` says, or the trait `of` of what it is for */
    void require_bounds(const RegionType &t, const List<Lifetime> &all,
                        const RegionScope &in, Location at);
    /* the signature of a definition.  is_own: of the function whose body this
       is, whose lifetimes are given */
    RegionSignature signature(Type *definition, bool is_own, Location at = {});
    /* ... whose bounds hold.  (after its arguments: what a type is may say which
       of its lifetimes are bound) */
    void require_bounds(const RegionSignature &of, Location at);
    /* ... with what the path to it gives, which is written `in` */
    void name_arguments(const RegionSignature &of, const Path &p,
                        const RegionScope &in, Location at);
    void name_arguments(const RegionSignature &of, const PathSegment &last,
                        const RegionScope &in, Location at);
    /* a t as p, a struct or a variant, writes it */
    RegionType written(const Path &p, Type *t, const RegionScope &in);
    /* an async function's own: what its body gives */
    RegionType output;
    const Expression *output_by = nullptr;
    /* the regions that have to be there while one is dropped */
    void dropped(const RegionType &of, OwnedArray<uint32_t> &out);

    OwnedArray<Region> regions;
    OwnedArray<RegionConstraint> constraints;
    /* what is written for a closure's parameter is for some 'a only, and has to
       be for<'a> */
    OwnedArray<Location> not_general;
    OwnedArray<RegionCoercion> coerced;
    /* they are what the `dyn A` says, from that one on.  (at the end of a body:
       what the type is may be known later) */
    void prove_coerced(uint32_t from);
    /* ... one call of what has a Fn trait */
    CalledTypes called(const RegionType &of);
    /* what the signature of the function itself says */
    OwnedArray<RegionConstraint> known;
    /* ... and the types that are in it */
    OwnedArray<RegionType> signed_types;
    /* `known` gets what a type of that kind declares of its generics */
    void imply(const RegionType &of);
    /* f, whose signature is `of`, as a fn pointer: its regions */
    void pointer_to(const Function &f, const RegionSignature &of,
                    OwnedArray<uint32_t> &out);
    /* a closure's, which is written where the names are those of `in` */
    ClosureRegions closure(const ClosureType &c, const RegionScope &in);
    /* ... for one call, or, Named, for its own body */
    ClosureRegions instance(const ClosureRegions &of, Region::Kind kind);
    /* null: it is not of this body */
    const ClosureRegions *known_closure(const Type &t) const;
    /* not one that is to be found in the body that is checked: its regions and
       constraints are those from `first_region` and `first_constraint` on */
    bool is_outer(uint32_t region) const
    {
        return region < first_region ||
               regions[region].kind != Region::Kind::Found;
    }
    uint32_t first_region = 0, first_constraint = 0;
    /* a closure's: those of what it captures, and the one of the reference to
       itself that a call has (0: none) */
    List<uint32_t> captured_regions;
    uint32_t called_with = 0;
    /* a type that is written has to be well-formed */
    void require_formed(const RegionType &of, Location at);
    /* ... and is made of others that have to be so, though it does not say so */
    void require_written(const TypeSyntax &s, const RegionScope &in,
                         Location at);
    void require_copy(const RegionType &of, Location at);
    /* the types are those of an item: Cause::Assignment is said of what a
       reference leads to, Argument of a bound */
    bool is_item = false;
    /* the names in the body, for what its own bounds say of a parameter */
    const RegionScope *body = nullptr;

  private:
    void fill(const TypeSyntax &s, Type *actual, const RegionScope &in,
              OwnedArray<uint32_t> &out);
    bool filled(const TypeSyntax &s, Type *actual, const RegionScope &in,
                OwnedArray<uint32_t> &out);
    bool fill_path(const TypeSyntax &s, Type *actual, const RegionScope &in,
                   OwnedArray<uint32_t> &out);
    bool fill_object(const TypeSyntax &s, Type *actual, const RegionScope &in,
                     OwnedArray<uint32_t> &out);
    bool is_endless(const Trait &of, uint32_t nested) const;
    uint32_t bound_of_trait(const Trait &of, const TypeSyntax &s,
                            const RegionScope &in);
    uint32_t object_of(const Generics &all, uint32_t which, const uint32_t *own,
                       const RegionScope &in) const;
    bool leaves_out(const TypeSyntax &t) const;
    bool is_unknown(const TypeSyntax &t, const RegionScope &in) const;
    bool leaves_out(const PathSegment &s) const;
    bool fill_function(const TypeSyntax &s, Type *actual, const RegionScope &in,
                       OwnedArray<uint32_t> &out);
    bool fill_opaque(const TypeSyntax &s, Type *actual, const RegionScope &in,
                     OwnedArray<uint32_t> &out);
    bool fill_projection(const Path &p, Type *actual, const RegionScope &in,
                         OwnedArray<uint32_t> &out);
    bool fill_associated(const RegionType &self, const TraitRef &of, Name name,
                         Type *actual, OwnedArray<uint32_t> &out,
                         const RegionTrait *as = nullptr,
                         const PathSegment *last = nullptr,
                         const RegionScope *at = nullptr);
    bool fill_binding(const Type &parameter, const Trait &of, Name name,
                      Type *actual, const PathSegment *last,
                      const RegionScope *at, OwnedArray<uint32_t> &out);
    void require_written(const TypeSyntax &s, const RegionScope &in);
    void fill_lifetimes(const PathSegment &s, uint32_t count,
                        const RegionScope &in, OwnedArray<uint32_t> &out);
    void fill_arguments(const PathSegment &s, const Type &actual,
                        const RegionScope &in, OwnedArray<uint32_t> &out);
    /* parameters and a result, as a binder's */
    void fill_signature(const List<TypeSyntax *> &parameters,
                        const List<Type *> &given, const TypeSyntax *result,
                        Type *result_type, const RegionScope &in,
                        uint32_t binder, OwnedArray<uint32_t> &out);
    uint32_t lifetime(const Lifetime &one, const RegionScope &in);
    uint32_t left_out(const RegionScope &in);
    /* a new binder, and a new lifetime of one */
    uint32_t new_binder()
    {
        binders.push_back(0);
        return bound_region | (binders.size() - 1);
    }
    uint32_t bound_by(uint32_t binder)
    {
        binders.push_back(binder);
        return bound_region | (binders.size() - 1);
    }
    uint32_t known_as(uint32_t region) const
    {
        if (!(region & bound_region) && regions[region].as)
            return regions[region].as;
        return region;
    }
    bool is_bound_by(uint32_t region, uint32_t binder) const
    {
        return (region & bound_region) && (binder & bound_region) &&
               binders[region & ~bound_region] == binder;
    }
    void add_binder(const List<LifetimeParameter> &names, uint32_t binder,
                    OwnedArray<RegionName> &out);
    /* ... which something has to hold for */
    void add_placeholders(const List<LifetimeParameter> &names,
                          OwnedArray<RegionName> &out);
    bool has_placeholder(const RegionTrait &t) const;
    CalledTypes called_types(const RegionType &of);
    CalledTypes called_parameter(const Type &t);
    /* it is called with any lifetimes that are bound in `given` */
    void call_with(const CalledTypes &its, const List<uint32_t> &given,
                   const Trait &of);
    /* the regions that are found, `all`, get what is bound in `other` */
    void become(const uint32_t *all, const uint32_t *other, uint32_t count);
    /* t's: all are `one`, or each a new one if that is 0 */
    void add(Type *t, uint32_t one, OwnedArray<uint32_t> &out);
    void add_fresh(Type *t, OwnedArray<uint32_t> &out)
    {
        add(t, 0, out);
    }
    uint32_t own_or(uint32_t one)
    {
        if (one)
            return one;
        return fresh();
    }
    uint32_t region_of(Type *parameter);
    void know_bound(uint32_t type, const Lifetime &one, const TraitRef &from);
    uint32_t bounds_of(const Type &t, const Trait &of,
                       const Path *&found) const;
    void formed(const RegionType &of, uint32_t nested);
    void formed_parts(const RegionType &of, Type *t, uint32_t nested);
    void formed_adt(const RegionType &of, uint32_t nested);
    /* whatever is an `of` outlives 'static, or a lifetime of the trait's */
    void outlive_trait(const RegionType &t, const Trait &of,
                       const RegionScope &in, uint32_t nested);
    void outlive_bound(const RegionType &t, const Path &bound,
                       const RegionScope &in, uint32_t nested);
    void name_lifetimes(const PathSegment &s, const List<uint32_t> &own,
                        const RegionScope &in, Location at);
    RegionType output_of(const Function &f, const RegionScope &in);
    /* what a closure is called with by one that asks for `bound` of it */
    void call_as(const RegionType &t, const Path &bound, const RegionScope &in);
    void prove_self(const Trait &of, const RegionScope &in);
    void prove(const RegionType &t, const Trait &of, const Path &bound,
               const RegionScope &in);
    void prove_bound(const RegionType &t, const Trait &of, const Path &bound,
                     const RegionScope &in);
    void prove_asked(const RegionType &t, const RegionTrait &asked,
                     const TraitRef &wanted);
    void prove_given(const RegionType &t, const RegionTrait &asked);
    void prove_super(const RegionType &t, const RegionTrait &asked);
    void supers_as(const RegionType &t, const RegionTrait &has,
                   const Trait &wanted, OwnedArray<RegionTrait> &found,
                   uint32_t nested);
    bool is_given(const Trait &of) const;
    List<RegionName> binder_of(const List<LifetimeParameter> &binder);
    RegionScope scope_of(const RegionType &t, const RegionTrait &asked,
                         const TraitRef &wanted, const FoundImpl &found);
    RegionTrait trait_as(const RegionType &t, const PathSegment &s,
                         const TraitRef &wanted, const RegionScope &in);
    RegionType argument_left_out(const RegionType &t, const Trait &of, Type *is,
                                 const OwnedArray<RegionType> &before);
    void know_trait(const RegionType &of, RegionScope &in);
    void prove_parameter(const Type &t, const RegionTrait &asked);
    uint32_t any_of_binder(uint32_t region) const;
    bool is_proved(const RegionType &t, const RegionTrait &asked,
                   const TraitRef &wanted);
    void prove_impl(const RegionType &t, const RegionTrait &asked,
                    const TraitRef &wanted, const FoundImpl &found);
    void equate(uint32_t a, uint32_t b);
    void equate(const RegionType &a, const RegionType &b);
    void equate(const RegionTrait &asked, const RegionTrait &has);
    /* a trait's function is called for a parameter of the body */
    void bind_trait(const Function &f, const RegionScope &in);
    void append(const RegionType &of, OwnedArray<uint32_t> &out)
    {
        for (const uint32_t region : of.regions)
            out.push_back(region);
    }
    /* the impl's generics by what its header has in the place of `of` */
    void match(const TypeSyntax &s, const RegionType &of, RegionScope &in);
    void relate(Type *t, const uint32_t *from, const uint32_t *to, uint8_t how,
                Location at, Cause cause);
    /* what is behind a binder, a fn pointer's types or a trait's arguments:
       `from`, `count` of them and the binder, is one that is used as `to`.
       one that has no binder yet gets that of the other */
    void relate_bound(Type *t, const uint32_t *from, const uint32_t *to,
                      uint32_t count, uint8_t how, Location at, Cause cause);
    void relate_parts(Type *t, const uint32_t *from, const uint32_t *to,
                      uint8_t how, Location at, Cause cause);
    /* ... with a new region for each that it binds */
    List<uint32_t> opened(const uint32_t *all, uint32_t count,
                          Region::Kind kind);
    uint32_t region_of_tail(const Type &t);
    void relate_opaque(const RegionType &from, const RegionType &to,
                       Location at, Cause cause);
    void dropped(const RegionType &of, OwnedArray<uint32_t> &out,
                 uint32_t nested);
    uint32_t self_region(const TypeSyntax &t, const RegionType &of,
                         const Impl *in);
    bool names_self(const TypeSyntax &t, const Impl *in) const;
    /* impl<X, I: A<B = X>>: X is what I's B is */
    void match_bound(const RegionType &of, const Path &bound, RegionScope &in);
    void bounds(const Generics &all, const RegionScope &in);
    void require(uint32_t longer, uint32_t shorter, Location at);
    void require(const RegionType &longer, uint32_t shorter, Location at);
    /* what has to outlive 'a if a value of the type does */
    void components(const RegionType &of, OwnedArray<uint32_t> &out);

    Program &program;
    Unit &unit;
    TypeTable &types;
    OwnedArray<ClosureRegions> closure_regions;
    /* of each bound region: its binder.  that of a binder is 0 */
    OwnedArray<uint32_t> binders;
    static constexpr uint32_t deepest_proof = 5;
    uint32_t nested_proofs = 0;
    /* what was asked since the outermost of them */
    struct Proof {
        TraitRef wanted;
        List<uint32_t> regions;
    };
    OwnedArray<Proof> proofs;
    /* the trait that is */
    const Trait *proved = nullptr;
    /* where the lifetimes that a signature's parameters have are collected */
    OwnedArray<uint32_t> *seen = nullptr;
    /* ... and were, for its result */
    const OwnedArray<uint32_t> *seen_before = nullptr;
    uint32_t depth = 0;
    /* where the one that is called is */
    Location called_at;
    /* what a lifetime that is left out becomes */
    Region::Kind made_kind = Region::Kind::Found;
    /* the signature is that of the function whose body this is */
    bool is_known = false;
    /* it is that of a closure, of a bound whose T is not known: nothing is said of
       a <T as A>::B<'a> there */
    bool is_of_closure = false;
    /* how many fields the type that is looked at is in */
    uint32_t fields_around = 0;
    /* RegionScope::object of the next type, or of the reference around it */
    uint32_t drop_count = 0; /* the types dropped() has looked at */
    uint32_t formed_count = 0;
    /* what formed() has asked for, and where it went no deeper */
    uint32_t asked_count = 0, formed_cut = 0;
    OwnedArray<uint32_t> of_parameters;
    /* why require() asks */
    Cause called_for = Cause::Other;
    uint32_t next_object = 0;
};

/* whether the lifetime is written in t */
/* only_given: not one that is only in <A as B<'a>>::C, which does not say what
   'a is */
bool names_lifetime(const TypeSyntax &t, Name name, bool only_given = false);
bool names_lifetime(const Path &p, Name name, bool only_given = false);
bool is_late(const Function &f, const LifetimeParameter &p);
/* how many of f's own lifetimes are no call's */
uint32_t early_lifetimes(const Function &f);

/* which of the generics (their lifetimes, then the others) the adt changes
   with; 0: it uses it nowhere */
const List<uint8_t> &variances_of(Unit &unit, Adt &a);
void check_generics_used(Unit &unit, Adt &a);
void check_alias_used(Unit &unit, const Alias &a);
/* E0309, E0310, E0477, E0478 and E0491 of the types in an item, whose
   parameters are open */
void check_formed(Program &program, const Adt &a, const Environment &in);
void check_formed(Program &program, const Impl &i, const Environment &in);
/* what `own`, the generics of an item of i's, says of lifetimes is known by the
   trait's item.  `in` is the item's, f its signature */
void check_not_stricter(Program &program, const Impl &i, const Environment &in,
                        const Generics &declared, const Function *f);
/* #[rustc_dump_variances] */
void dump_variances(Unit &unit, Adt &a);

} // namespace rust

#endif
