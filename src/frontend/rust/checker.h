/*
 * checker.h: the type checker of one function's instance or one constant.
 *
 * An instance is checked with its generics standing for its arguments, as a
 * C++ template's is: what the checker finds is left in the syntax tree's
 * result fields, for the lowering that follows at once.  A type that is not
 * known yet is an unknown of the TypeTable; when the whole body has been
 * read, finish() replaces every unknown by what was found and checks what
 * needed the types: operators, casts, literals' ranges, bounds, whether a
 * match has an arm for every value.
 *
 * Moves are checked after it (flow.h); loans are not (doc/PLAN-rust.md).
 */
#ifndef VCC_FRONTEND_RUST_CHECKER_H
#define VCC_FRONTEND_RUST_CHECKER_H

#include "program.h"

namespace rust
{

struct FlowBody;

/* the type of several expressions one of which is the value: branches, arms,
   a loop's breaks */
struct Join {
    Type *type = nullptr;
    /* the context decided the type */
    bool is_demanded = false;
    /* those that do not end, of any type */
    OwnedArray<Expression *> endless;
    /* functions and closures of j.type, for one that differs */
    OwnedArray<Expression *> callables;
    /* references of j.type */
    OwnedArray<Expression *> references;
};

/* a function's own `impl A` result while its body is checked: unknown until
   that says what it is */
struct Hidden {
    const TypeSyntax *syntax = nullptr;
    Type *type = nullptr;
    /* of an alias, with its arguments, and what its bounds are written in;
       null: of the function that is checked */
    Type *alias = nullptr;
    const Environment *in = nullptr;
    bool is_binding = false; /* let x: impl A */
};

struct OpenLoop {
    Expression *loop = nullptr;
    Join *join = nullptr;
    OpenLoop *outer = nullptr;
    bool is_in_condition = false; /* a while's */
};

/* a struct's, a tuple's or an only variant's pattern: each field is matched by
   itself */
bool is_apart(const Pattern *p);
/* whether p says nothing of the place it is matched against */
bool takes_nothing(const Pattern *p);

/* what a function moves values with destructors out of (check-closures.cpp) */
struct MovedPlaces {
    OwnedArray<const Expression *> moved;
    /* S { a: 1, ..base }: base's other fields */
    OwnedArray<const Expression *> bases;
    struct Matched {
        const Expression *value = nullptr;
        Pattern *pattern = nullptr;
    };
    OwnedArray<Matched> matched;
    /* a closure takes the place */
    struct Captured {
        const Capture *capture = nullptr;
        Location at;
    };
    OwnedArray<Captured> captured;
};
/* those of a checked body, either one */
void find_moves(Program &program, Expression *e, const Block *block,
                MovedPlaces &out);
/* the variable that e, dereferenced `peeled` times more, is a part of, and the
   steps from there; null: it is no such place */
Local *place_of(Program &program, const Expression &e, uint32_t peeled,
                OwnedArray<PlaceStep> &steps);

/* where a type that nothing says is best written (annotations.cpp).  type: of
   the variable, parameter or result that it is written for */
struct AnnotationSource {
    bool is_found = false;
    Location at;
    Type *type = nullptr;
};

/* newer-captures.cpp: `now` is what a closure of an earlier edition has, and
   `newer` what it would have from 2021 on */
void check_newer_captures(Program &program, const Expression &made,
                          const List<Capture> &now,
                          const OwnedArray<Capture> &newer);

/* how a method takes its receiver */
/* (rustc's limit is its recursion_limit too) */
inline constexpr uint32_t most_dereferences = 128;

enum class SelfMode : uint8_t {
    Any,
    Value,
    Reference,
    MutableReference,
    Wrapped, /* Box<Self> */
};

/* "&self" and the like, of a function that has one */
const char *self_text(const Program &program, const Function &f);

/* p as *const _, whose _ something else may say */
struct OpenCast {
    Expression *value = nullptr;
    Type *to = nullptr;
};

/* a type that a body names */
struct WrittenType {
    Location at;
    Type *type = nullptr;
};

/* the innermost `unsafe { }` around what is checked */
struct UnsafeBlock {
    bool is_used = false; /* by what is in no other such block in it */
};

class Checker
{
  public:
    /* the crate whose code is checked, or null */
    /* what is checked now */
    Location place() const
    {
        return reached;
    }
    const Module *crate() const
    {
        if (!environment.module)
            return nullptr;
        return environment.module->root();
    }
    /* the function whose body this is checking; null: a constant's */
    const Type *own_body() const
    {
        return checked;
    }
    explicit Checker(Program &of) : program(of), unit(of.unit), types(of.types)
    {
    }
    void check_kept(bool all);
    /* false: errors were reported */
    bool check_function(Type *of);
    /* a `where` of in's that names no parameter does not hold */
    bool is_impossible(const Environment &in, bool as_written);
    bool check_constant(Constant &c);
    /* ... whose value is written where the names are in's */
    bool check_value(Constant &c, const Environment &in);
    Type *opened_type(Type *opaque);
    Type *bound_type(const TypeSyntax &syntax, const Environment &in);
    Type *own_opened_type(const Type *opaque);
    /* a method is looked for: what an opaque type is stays open */
    bool is_probing = false;
    bool is_passed_over(const Function &f);
    void require_field(Location at, const char *code, const Variant &v,
                       const FieldSyntax &field);
    bool takes_unstable = false, passed_over = false;
    bool passes_own = false; /* not a number's own methods */
    /* null: a constant is */
    const Type *checked_instance() const
    {
        return checked;
    }
    const Function *checked_function() const
    {
        if (!checked)
            return nullptr;
        return checked->function;
    }
    bool opens_types() const
    {
        return !hidden.empty();
    }
    /* the body that is checked is f's */
    bool checks(const Function &f) const
    {
        return checked && checked->function == &f;
    }
    bool is_in_library() const
    {
        return environment.module && environment.module->in_core;
    }
    /* the closures in what was checked, one in another after it */
    const OwnedArray<Type *> &own_closures() const
    {
        return closures;
    }
    /* the associated constants in it that are generic */
    void used_constants(OwnedArray<Type *> &out) const;
    /* what is_unreached says of all that was checked */
    void mark_unreached();
    /* ... and the others, once each time they are named */
    OwnedArray<Constant *> named_constants() const;
    /* what an impl of a trait declares against the trait */
    void check_parameters_used(Impl &i);
    void check_impl(Impl &i);
    bool check_endless(Impl &i);
    bool is_ending = false; /* check_endless() found one */
    void check_coherence(Impl &i);
    void check_replaced(Impl &i);
    void check_duplicates(Impl &i);
    void check_all_given(const Impl *i);
    void check_derived(Adt &a, uint32_t flag, const Trait &trait);
    void check_derives(Adt &a);
    void check_union(Adt &a);
    void check_generics(const Generics &of, const Module &in);
    /* `const A` is of a trait that may be so */
    void check_constness(const List<Path *> &bounds);
    void check_constness(const Generics &of);
    void check_fields(Adt &a);
    void check_simd(const Adt &a, const Environment &in);
    void check_signature(Function &f);
    void check_handler(const Function &f, const Environment &in);
    /* ---- what C has no equivalent of (foreign-types.cpp) ---- */
    void check_foreign_types(Function &f, const Environment &in);
    void check_foreign_pointers(const TypeSyntax *t, const Environment &in);
    void check_foreign_static(const Constant &c, Type *t);
    /* what a `self: A` may lead to Self by: what the library says does; an
       impl of Receiver; and `*const Self` */
    enum class Receivers : uint8_t { Library, Traits, Pointers };
    Type *receives(Type *t, Receivers by, const Environment &in);
    bool is_receiver(const Function &f, Type *t, Receivers by,
                     const Environment &in);
    void check_receiver(const Function &f, const Environment &in);
    bool is_cyclic(const Trait &t);
    void check_trait(Trait &t);
    Environment open_impl(Impl &i);
    void check_alias(const Alias &a);
    void check_inherent(const Impl &i, const Type &self);
    void check_header(Impl &i);
    void check_static(Constant &c);
    void check_implementables();
    void check_implementation(const Implementation &one);
    void check_implementation_of_static(const Implementation &one);
    bool may_be_in_union(Type *t) const;

  private:
    /* ---- the frame (check.cpp) ---- */
    void enter(const Environment &in);
    bool check_body(Type *of);
    void lay_out_coroutines(const Type &of);
    void lay_out_coroutines(const Type &of, Type *t);
    /* false: a bound of the function's `impl A` does not hold */
    void drop_kept();
    void forget_kept();
    void place_kept(Location at);
    bool keeps_wrong(Location at);
    bool settle_hidden(Unmet &missing, Location &at);
    void check_lifetimes();
    bool check_flow();
    void check_flow(const FlowBody &body, const Type *of_closure);
    void note_hidden();
    void erase_closures();
    Type *revealed(Type *t);
    bool may_be_said(const Type *t, const Path &bound, const Module &in) const;
    uint32_t reveal_depth = 0;
    const Environment *environment_of(const Hidden &h) const;
    void reveal();
    void check_defining(const Function &f, const Type &t);
    void check_defining_lifetimes(const Function &f);
    void check_definition(const Function &f, const Type &alias);
    void reveal_aliases();
    bool refuse_endless(Type *is, const Function &alias);
    bool finish(uint32_t errors_before);
    void finish_expression(Expression *e);
    void finish_known();
    static bool is_known(const Expression &e);
    void finish_cast(Expression *e);
    void check_become(Expression *e);
    void finish_become(const Expression &e);
    void finish_operator(Expression *e);
    void refuse_operands(const Expression *e, Type *left, Type *right);
    void refuse_operator(const Expression *e, Type *of, const char *code,
                         const char *spelling);
    void refuse_comparison(Expression *e, Type *left);
    void check_transmute(Location at, const Type &callee);
    void finish_call(Expression *e);
    /* e: what names the function, or calls it as a method */
    void check_bounds(const Expression &e, Type *definition);
    bool is_said_by_others(const OwnedArray<Unmet> &missing, size_t i) const;
    Location blamed(const Expression &e, const Function &f,
                    const Unmet &missing) const;
    bool refuse_arguments(Location at, Type *callee, Type *given);
    void unsatisfied(Location at, const Unmet &missing);
    void refuse_call(Location at, const char *what, const Function *f);
    void check_constant_call(const Expression &e, Type &callee,
                             const char *what);
    void check_constant_use(const Expression &e);
    void check_constant_borrows(const Expression &value, bool may_change);
    void check_constant_comparison(const Expression &e);
    /* ---- the types that items write (wellformed.cpp) ---- */
    bool check_written(Location at, Type *t);
    /* ... of a body, whose types are known at its end */
    Type *written_type(const TypeSyntax &syntax);
    void check_written();
    bool check_written(Location at, const TraitRef &trait);
    void check_written(const TypeSyntax &syntax, const Environment &in);
    void check_written(const Generics &generics, uint32_t first,
                       const Environment &in);
    void check_given(const Alias &given, const Environment &in,
                     bool is_constant);
    uint32_t parameters_in(const TraitRef &wanted, const Environment &in);
    void check_defaults(const Generics &generics, const Environment &in);
    /* first: which of in's arguments is the first generic's */
    void check_conflicts(const Generics &generics, uint32_t first,
                         const List<Path *> &supertraits,
                         const Environment &in);
    bool check_object(Location at, Type *t);
    void check_aliases(OwnedArray<Program::WrittenAlias> &all);
    bool supertraits_hold(const Path &bound, Type *of, const Environment &in,
                          Unmet &missing);
    void check_supertraits(const Impl &i, const Environment &in);
    void check_lifetimes_used(Impl &i);
    bool has_part(Type *t, Type *parameter);
    bool finds_by(Type *of, const Path &bound, const Environment &in,
                  OwnedArray<bool> &is_found);
    void check_sized_items(const Impl &i, Type *self);
    void check_impl_function(const Impl &i, Function *own, Function *declared);
    void check_impl_type(const Alias &own, const Alias &declared);
    List<Type *> declared_parameters(const Generics &own,
                                     const Generics &declared);
    void check_not_stricter(Impl &i, const Generics &own,
                            const Generics &declared, const Function *f);
    void require_declared(const Path &bound, Type *t, const Environment &in);
    /* the types that the traits of what was found so far decide, for those
       not known yet */
    void settle();
    void settle_repeats();
    bool settle_once();
    void erase();
    /* t as far as it is known, settled if it is not */
    Type *settled(Type *t);
    Type *opened(Type *t);
    Type *required(Type *t);
    void check_parts(Type *of, const Trait &trait);
    bool parts_hold(const Type &t, const Type &from, const Type &to,
                    Unmet &missing);
    void check_hidden_bounds();
    bool differs_from_known();
    void check_defined();
    Type *undefined_by(Type *t);
    void mismatch(Location at, Type *expected, Type *found);
    void require_unsafe(Location at, const char *what);

    /* ---- expressions (check-expressions.cpp) ---- */
    /* e's type; expected: a type it will probably be of, or null */
    Type *check(Expression *e, Type *expected);
    /* e checked as a value of type `to`, coerced to it if need be */
    void demand(Expression *e, Type *to);
    /* e, checked, coerced to `to`; false: there is no such coercion */
    bool coerce(Expression *e, Type *to);
    bool unsizes(Expression *e, Type *from, Type *to, Type *whole);
    bool coerce_to_object(Expression *e, Type *from, Type *to, Type *whole);
    bool coerce_reference(Expression *e, Type *from, Type *to);
    bool is_lent_whole(const Expression &e, Type *from) const;
    bool coerce_shared(Expression *e, Type *from, Type *to);
    bool coerce_struct(Expression *e, Type *from, Type *to);
    void adjust(Expression *e, Adjustment how, Type *to);
    Type *check_kind(Expression *e, Type *expected);
    void refuse_suffix(const Expression &e, const char *kind, const char *of,
                       std::string_view letters);
    void refuse_base(const Expression &e);
    void check_literal(const Expression &e);
    Type *wrong_literal(const Expression &e);
    Type *check_integer(Expression *e, Type *expected);
    bool may_compare_others(const Expression &e, Type *left);
    Type *compared_with(const Expression &e, Type *left);
    void compare(Expression *e);
    Type *check_binary(Expression *e);
    Type *check_assignment(Expression *e);
    Type *check_compound(Expression *e);
    Type *check_operator_trait(Expression *e, const Trait &t);
    Type *operator_result(Expression *e, const Trait &t);
    bool check_comparison(Expression *e);
    bool check_right_operand(Expression *e, const Trait &t, Type *left);
    void require_coherent(Impl &i);
    void lacks_item(const Impl &i, Name name);
    bool adds_order(const Impl &i, const Adt &a) const;
    void check_unspecialized(Impl &i);
    void require_unique(Impl &i, Name name, Location at);
    bool is_later_twin(Impl &i, Impl *other, Location at);
    void require_replaceable(Impl &i, Name name, Location at);
    void require_constant_parts(Location at, Type *t);
    void refuse_requirement(const Impl &i, Location at);
    bool check_orphan(const Impl &i, const TraitRef &from);
    bool check_automatic(const Impl &i, const Type &self);
    void check_overlaps(Impl &i, const Type &self, bool is_allowed);
    bool check_implementer(const Impl &i, Type *self);
    bool check_coercion(const Impl &i, Type *self, const TraitRef &from);
    bool may_be_copy(Location at, Type *t);
    /* t is known at last: a place or a result of it has a size */
    bool is_undispatched(const Type &t);
    void require_value_size(Location at, Type *t);
    bool require_size(Location at, Type *t);
    bool require_parts(Location at, Type *t);
    void read_operand(Expression *e);
    Type *check_cast(Expression *e, Type *wanted);
    void coerce_cast(Expression *value, Type *to);
    bool settle_later();
    void settle_constants();
    bool has_field(const Type &t, const Expression &e) const;
    Type *check_field(Expression *e);
    Type *check_index(Expression *e);
    void demand_index(Expression *e, const Type &t);
    Type *check_range(Expression *e, Type *expected);
    Type *check_tuple(Expression *e, Type *expected);
    Type *check_array(Expression *e, Type *expected);
    Type *check_constant_block(Expression *e, Type *expected);
    Type *check_struct(Expression *e, Type *expected);
    Type *check_try(Expression *e);
    void convert_error(Expression *e, Type *error, Type *to);
    bool is_place(const Expression *e) const;
    void require_mutable(Expression *e, Location at, bool is_assigned);
    void check_matched(Expression *e, Pattern *p, Type *t);
    Type *dereferenced(Type *t, bool is_mutable, Type *&callee);
    void endless_dereference(Location at);
    uint32_t dereference_depth = 0; /* of patterns that stand for `*` */
    Type *index_by_trait(Expression *e, Type *t);
    bool index_mutable(Expression *e);
    bool dereference(Expression *&e, uint32_t &peeled, Type *&t);
    static void without_implicit(Expression *&e);
    /* the type under t's references, their count added to peeled */
    Type *peel(Type *t, uint32_t &peeled);

    /* ---- control flow (check-control.cpp) ---- */
    Type *check_block(Block *b, Type *expected, bool demanded);
    Type *check_block_expression(const Expression &e, Type *expected,
                                 bool demanded);
    void check_statement(Statement &s);
    void check_condition(Expression *e);
    Type *check_without_else(Location at, Expression *value, Type *wanted);
    Type *check_if(Expression *e, Type *expected, bool demanded);
    Type *check_match(Expression *e, Type *expected, bool demanded);
    Type *check_loop(Expression *e, Type *expected, bool demanded);
    Type *check_for(Expression *e);
    Type *for_element(Expression *e);
    Type *check_jump(Expression *e);
    Type *pointer_to(Type *callable);
    void join(Join &j, Expression *e, Type *expected);
    bool join_references(Join &j, Expression *e);
    Type *given_arguments(Type *of, const PathSegment &variant);
    /* what `&raw` takes the address of, which reads nothing */
    const Expression *raw_operand = nullptr;
    Type *joined(Join &j);
    Type *matched_type(Expression *e);
    Type *said_by_branches(Expression *e, Type *wanted, Join &j);

    /* ---- paths and calls (check-calls.cpp) ---- */
    Type *check_path(Expression *e, Type *expected);
    Type *check_associated(Expression *e, Type *expected);
    void make_constructor(Expression *e);
    Type *use_variant(Expression *e, Variant *v, Type *of);
    Type *instance_of(Function *f, List<Type *> outer, const PathSegment &s);
    bool has_open_closure(Type *t);
    bool is_open(Type *definition);
    Type *instance(Type *definition);
    Type *check_trait_item(Expression *e, const TraitRef &from);
    Type *use_constant(Expression *e, Type *definition);
    Type *find_bounded(Type *parameter, const PathSegment &s, SelfMode mode);
    Type *find_own(Type *of, const PathSegment &s, SelfMode mode);
    bool was_borrowed(const Type *of) const;
    void use_trait(const Trait &t);
    Type *find_of_trait(Type *of, const PathSegment &s, SelfMode mode);
    Type *find_associated(Type *of, const PathSegment &s, SelfMode mode);
    void take_constant(Expression &call);
    void require_features(Location at, const Function &callee);
    bool is_called_unit(const Expression &callee);
    Type *check_call(Expression *e, Type *expected);
    Type *check_variant_call(Expression *e, Type *expected);
    Type *call_through(Expression *e, uint32_t count, Type *t);
    Type *check_method_call(Expression *e, Type *expected);
    List<Type *> expected_parameters(const SignatureTypes &signature,
                                     Type *expected);
    void check_argument(Expression *e, Type *parameter, Type *hint);
    void no_method(const Expression *e, const char *type);
    Type *find_wrapped(Type *t, const PathSegment &s, bool of_trait);
    Type *find_method(Expression *e, Type *receiver);
    Type *refuse_value(Expression *e);
    bool refuse_method_value(Expression &e);
    Type *find_delegated(Expression *e, Type *receiver);
    bool fits_delegated(Type *callee, Type *receiver);
    /* the name of the function whose arguments are checked */
    Location called_at;
    void check_assembly_constants(const Expression &e);
    void check_arguments(Expression *e, List<Type *> parameters, uint32_t first,
                         bool is_variadic, List<Type *> hints = {});

    /* ---- closures (check-closures.cpp) ---- */
    Type *closure_type(Expression *e);
    bool expects_call(const List<Path *> &bounds, Type *of,
                      const Environment &in, SignatureTypes &out);
    Type *expected_output(Type *expected);
    bool expects_by_impl(const List<Path *> &bounds, Type *t,
                         const Environment &in, Type *expected,
                         SignatureTypes &out);
    bool expected_call(Type *expected, SignatureTypes &out);
    bool expects_argument(const Environment &in, Type *expected,
                          SignatureTypes &out);
    Type *check_closure(Expression *e, Type *expected);
    Type *check_await(Expression *e);
    Type *call_async(Expression *e, uint32_t count, Type *t);
    Type *check_yield(Expression *e);
    void settle_results();
    Type *said_by_never(Type *t);
    Type *said_before_object(Type *from, Type *to);
    void find_captures();
    void finish_closure_use(Expression *e);

    /* ---- patterns (check-patterns.cpp) ---- */
    enum class Binding : uint8_t { Value, Reference, MutableReference };
    void check_dereferenced(Pattern *p, Type *type, Binding mode);
    bool looks_behind(const Pattern &p, const Type &t);
    void check_slice_pattern(Pattern *p, Type *type, Binding mode);
    bool fits_mutability(const Pattern &p, const Type &t, Binding mode) const;
    /* the reference that a pattern borrows by, the one that is matched */
    enum class Layers : uint8_t { Inherited, Written, Both };
    Layers eaten_by(const Pattern &p, const Type &t, Binding mode) const;
    bool eats_reference() const;
    void check_pattern(Pattern *p, Type *type, Binding mode);
    void check_whole_pattern(Pattern *p, Type *type);
    void not_implicit(Location at, bool &what);
    void check_binding(Pattern *p, Type *type, Binding mode);
    void check_variant_pattern(Pattern *p, Type *type, Binding mode);
    void check_alternatives(Pattern *p, Type *type, Binding mode);
    Variant *variant_of_path(const Path &path, Namespace n, Type *&type);
    /* what a lone name is a pattern of, if not a new variable */
    bool names_value(Name name) const;
    const char *shadowed(const Pattern &p) const;
    bool names_associated(const Path &path);
    /* reports a name that is not visible here */
    void require_visible(Location at, const char *code, const char *what,
                         Name name, Visibility visibility);
    void finish_pattern(Pattern *p);
    void check_float_range(const Pattern &p);
    Bits pattern_value(Expression *e, Type *type);

    Local *find_local(Name name, uint32_t expansion) const;
    bool is_label(const Expression &jump, const Expression &loop) const;

    Program &program;
    Unit &unit;
    TypeTable &types;
    Environment environment;
    /* the last method found of a trait that is not in scope */
    const Trait *out_of_scope = nullptr;
    /* ... of a type's own that may not be named here */
    const Function *private_method = nullptr;
    /* null: a constant's value */
    Type *result = nullptr;
    /* what is being checked, as it is instantiated; null: a constant */
    Type *checked = nullptr;
    const Constant *checked_constant = nullptr;
    /* it is evaluated at compile time: it calls only const functions */
    /* what the body, as far as it is checked, is a part of */
    Constness called_from = Constness::Never;
    /* how many of `scope` a `const { }` is inside, and may not use */
    size_t outside_constant = 0;
    const Type *open_question(const Expression &e, TraitRef &about) const;
    void refuse_open_question(const Expression &e);
    uint32_t began = 0; /* the errors before what is checked now */
    void needs_annotation(Location at, Type *unknown);
    static Type *first_unknown(Type *t, bool &is_constant);
    AnnotationSource annotation_source(Type *unknown) const;
    void refuse_first_unknown(Location at, Type *of);
    void refuse_unknown(Location at, const char *code, Type *unknown);
    void needs_annotation(const Expression &e);
    /* the closure whose body is being checked, or null */
    Type *closure = nullptr;
    OwnedArray<Type *> closures;
    OwnedArray<Hidden> hidden;
    /* checked, with the parameters its body sees */
    Type *own_definition = nullptr;
    /* the structs and variants whose fields are being checked */
    OwnedArray<Type *> open_values;
    /* an associated type that is not what was taken for it */
    struct Contradiction {
        Type *expected = nullptr, *found = nullptr;
        Location at;
    };
    OwnedArray<Contradiction> contradictions;
    /* the expression checked last */
    Location reached;
    OwnedArray<Local *> scope;
    OwnedArray<Expression *> expressions;
    /* an `if` with an `else`: expressions[then..otherwise) are of its first
       branch, those before `end` of its second */
    struct Choice {
        const Expression *condition = nullptr;
        size_t then = 0, otherwise = 0, end = 0;
    };
    OwnedArray<Choice> choices;
    /* instances whose arguments are not all known yet */
    OwnedArray<Type *> open_instances;
    OwnedArray<Type *> open_repeats; /* the types of [a; n] */
    /* the types of values that are made, whose bounds may say what an argument
       is: struct A<T: B>, only i64 has B, A { x: 1 } */
    OwnedArray<Type *> open_adts;
    void bounds_decide(Type *of);
    OwnedArray<OpenCast> open_casts;
    /* the comparisons whose left operand's type is not known yet */
    OwnedArray<Expression *> open_comparisons;
    struct OpenOperator {
        Expression *of = nullptr;
        Type *result = nullptr;
    };
    OwnedArray<OpenOperator> open_operators;
    bool is_asked_of_impl(Type *t) const;
    void settle_operator(const OpenOperator &one);
    bool settle_operators(bool is_last);
    OwnedArray<Pattern *> patterns;
    OwnedArray<WrittenType> written_types;
    OwnedArray<Program::WrittenAlias> written_aliases;
    uint32_t supertraits_depth = 0;
    OwnedArray<Local *> locals;
    /* a let's, parameter's or for's: they must match every value */
    bool is_in_let = false; /* the pattern of a `let` without an `else` */
    struct Destructured {
        Pattern *pattern = nullptr;
        const Expression *value = nullptr;
        bool may_fail = false; /* let ... else */
    };
    OwnedArray<Destructured> destructured;
    OpenLoop *loops = nullptr;
    /* those around the closure or constant block: a label of theirs is known,
       but not to be left from here */
    OpenLoop *loops_around = nullptr;
    /* where the pattern being checked began to add to scope; its
       alternatives share their variables */
    size_t pattern_scope = 0;
    /* what the pattern says where it borrows already (edition 2024) */
    struct {
        Location at; /* the first */
        bool borrows = false, dereferences = false, is_mutable = false;
    } explicit_parts;
    /* a & is around it, one that is for a `&mut` too: nothing in it borrows
       mutably */
    bool is_behind_shared = false, is_behind_and = false;
    /* ... said of a body that is right */
    struct ImplicitPattern {
        Location at;
        const char *what = nullptr;
    };
    OwnedArray<ImplicitPattern> implicit_patterns;
    bool in_alternative = false;
    bool in_unsafe = false;
    UnsafeBlock *unsafe_block = nullptr;
    /* the ones that are of use in those not yet at their end */
    OwnedArray<Location> useful_unsafe;
    /* of `a;`, for the lints (must-use.cpp) */
    OwnedArray<const Expression *> discarded;
    OwnedArray<const Statement *> lets; /* and loops */
    OwnedArray<const Expression *> loops_over;
    Features features = 0; /* the function's */
    /* control does not come here */
    bool ended = false;
    static constexpr uint32_t deepest_nesting = 1000;
    uint32_t depth = 0;
};

/* a type an expression has where it is used, its coercion done */
inline Type *used_type(const Expression *e)
{
    if (e->adjusted)
        return e->adjusted;
    return e->type;
}

/* what patterns are matched with */
struct Matched {
    Type *type = nullptr;
    const Expression *value = nullptr; /* null: a value of its own */
    bool is_condition = false;         /* it may match nothing */
};

/* whether some value of the type is matched by none of the patterns, which are
   in the module `in` (exhaustive.cpp); variant: one that is not, if the value
   is an enum's */
enum class Coverage : uint8_t { All, Missing, TooLarge };
/* b"ab" as [b'a', b'b'] */
Pattern *bytes_pattern(Unit &unit, const Pattern &p);
Coverage patterns_cover(Program &program, const Module &in,
                        const OwnedArray<Pattern *> &patterns,
                        const Matched &matched, const Variant *&missing);
/* the lint unreachable_patterns, for a match */
void check_reached(Program &program, const Module &in, const List<Arm> &arms,
                   const Matched &matched);
/* ... for one pattern alone */
void check_reached(Program &program, const Module &in, Pattern *p,
                   const Matched &matched);

} // namespace rust
#endif
