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
struct Environment {
    List<Generic> outer, inner;
    List<Type *> arguments;
    Type *self = nullptr;
    /* what declares Self::Name, in a trait or an impl of one */
    const Trait *trait = nullptr;
    /* what private fields and methods may be named from */
    Module *module = nullptr;
    /* in a function's body: `_`, and generic arguments left out */
    bool allows_unknown = false;
};

struct SignatureTypes {
    List<Type *> parameters;
    Type *result = nullptr;
};

/* an impl and the arguments of its generics */
struct FoundImpl {
    Impl *impl = nullptr;
    List<Type *> arguments;
};

/* a constant is evaluated, or not one, or its arithmetic overflows */
enum class Evaluation : uint8_t { Done, NotConstant, Overflow };

/* bits as type keeps them: extended from its width by its signedness */
uint64_t integer_wrapped(uint64_t bits, const Type &type);

class Program
{
  public:
    explicit Program(Unit &crate_unit);

    Unit &unit;
    TypeTable types;

    /* ---- names and types ---- */
    Type *convert(const TypeSyntax &syntax, const Environment &in);
    /* the type a path of one or two segments names; null: none does (not
       reported) */
    Type *type_of_path(const Path &path, uint32_t segments,
                       const Environment &in);
    /* <of as some trait>::name, or <of as only>::name; null: no impl has
       one */
    Type *associated_type(Type *of, Name name, const Trait *only);
    /* the trait that s, Self or a bounded generic, takes ::name from, or
       null: it may be any */
    const Trait *trait_declaring(const PathSegment &s, Name name,
                                 const Environment &in);
    /* the types given to the generics `of` at s, or unknown ones */
    List<Type *> arguments_of(const PathSegment &s, const List<Generic> &of,
                              const Environment &in);
    /* the library's own item of the name (Unit::library), which it has */
    const Definitions &library_item(const char *name) const;
    /* t or one of its supertraits is `wanted` */
    bool extends(const Trait &t, const Trait &wanted);
    /* a unique type of a library's enum or struct, `Option` of T */
    Type *prelude_type(const char *name, List<Type *> arguments);
    Function *prelude_function(const char *name) const;

    /* ---- functions ---- */
    /* t or one of its supertraits is `wanted` */
    bool extends(const Trait &t, const Trait &wanted);
    /* the bounds of a parameter's type (Type::is_parameter) say it has t */
    bool is_bounded(const Type &parameter, const Trait &t);
    /* the instance with its generic arguments as parameters */
    Type *with_parameters(Type *definition);
    Environment environment_of(Type *definition);
    SignatureTypes signature_of(Type *definition);
    /* a trait's function as the impl for its Self has it, or itself (its
       default body); other functions as they are; null: no impl */
    Type *implementation_of(Type *definition);
    /* what a function's generics are called with: its impl's and its own,
       or Self's one more and its own */
    static uint32_t generic_count(const Function &f);

    /* ---- structs and enums ---- */
    Type *field_type(Type *adt, const Variant &v, uint32_t i);
    const Layout &layout_of(Type *t);
    /* a type without a finite size was reported: layouts are not to be used */
    bool has_infinite_type = false;
    /* the enum's discriminants numbered and its tag chosen */
    void number_variants(Adt &a);
    /* an enum whose variants have no fields: kept as its tag alone */
    static bool is_plain_enum(const Type &t);

    /* ---- traits ---- */
    bool satisfies(Type *t, const Trait &trait);
    /* commits: what the match finds of t's unknown parts stays found */
    bool find_impl(const Trait &trait, Type *t, bool commits, FoundImpl &out);
    /* the first bound of generics their arguments do not satisfy, or null */
    const Trait *unsatisfied(List<Generic> generics, List<Type *> arguments,
                             Type *&by);
    bool is_copy(Type *t)
    {
        return satisfies(t, *copy_trait);
    }
    /* f in impl i matched against receiver type t */
    bool match_self(const Impl &i, Type *t, List<Type *> &arguments);

    /* ---- constants ---- */
    /* an integer, bool or char constant's bits */
    Evaluation evaluate(const Expression &e, Type *type, const Environment &in,
                        uint64_t &bits);
    /* the constant or static a path names, or null */
    Constant *constant_of_path(const Path &path);
    /* an array's length */
    uint64_t length_of(const Expression &e, const Environment &in);
    Type *constant_type(Constant &c);
    /* u8::MAX: the number a type calls name, its bits or its value */
    bool known_number(Type *of, Name name, Type *&type, uint64_t &bits,
                      double &floating);

    Trait *copy_trait = nullptr, *equal_trait = nullptr,
          *compare_trait = nullptr, *clone_trait = nullptr,
          *debug_trait = nullptr, *display_trait = nullptr,
          *iterator_trait = nullptr;

  private:
    Type *converted(const TypeSyntax &syntax, const Environment &in);
    Type *type_of_segment(const PathSegment &s, const Environment &in);
    Type *type_of_item(const Definitions &d, const PathSegment &s,
                       const Environment &in);
    bool parts_satisfy(Type *t, const Trait &trait, uint32_t derive);
    Layout *laid_out(Type *t);
    bool is_nullable(Type *t, Layout &made);
    void place_fields(OwnedArray<FieldLayout> &fields, uint64_t from,
                      Layout &in);
    Type *stated_type(const Expression &e, const Environment &in);
    Type *stated_by_kind(const Expression &e, const Environment &in);
    Evaluation evaluate_binary(const Expression &e, Type *type,
                               const Environment &in, uint64_t &bits);
    Trait *required_trait(const char *name, Marker marker);
    static constexpr uint32_t deepest_constant = 200;
    uint32_t depth = 0, layout_depth = 0;
};

} // namespace rust
#endif
