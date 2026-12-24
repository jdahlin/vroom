/*
 * types.h: the types of a crate, each made once, and the unknown ones that
 * inference finds (reference.types, .type-layout).
 *
 * A type without unknown parts is unique: two are the same type if their
 * pointers are equal.  One with an unknown part is unique only once resolve()
 * has replaced each unknown by what it stands for.
 */
#ifndef VCC_FRONTEND_RUST_TYPES_H
#define VCC_FRONTEND_RUST_TYPES_H

#include "syntax.h"
#include "unit.h"

namespace rust
{

/* a variant's fields as laid out */
struct FieldLayout {
    Type *type = nullptr;
    uint64_t offset = 0;
};

struct Layout {
    uint64_t size = 0;
    uint32_t align = 1;
    /* a tuple's or struct's fields; an enum's variants in order */
    List<List<FieldLayout>> variants;
    /* an enum of a pointer or nothing has no tag: the pointer is null in the
       variant that is not pointer_variant */
    bool is_tagless = false;
    uint32_t pointer_variant = 0;
};

/* Trait<A, B> for a type: Self, then the trait's own arguments, as the first
   arguments of a Definition of one of its functions */
struct TraitRef {
    const Trait *trait = nullptr;
    List<Type *> arguments;
    explicit operator bool() const
    {
        return trait != nullptr;
    }
    Type *self() const
    {
        return arguments[0];
    }
};

struct Environment;

/* what a generic's body knows of its T, of Self in a trait, or of a type of
   such a one's trait (T::Item): the bounds.  While an instance is checked it
   is a type of its own, whatever type it stands for there; the lowering has
   only that one (TypeTable::erase) */
struct TypeParameter {
    Name name;
    /* <T as from>::name; none: a parameter */
    TraitRef from;
    Type *stands_for = nullptr;
    bool is_self = false;
    bool may_be_unsized = false;
    List<Path *> bounds;
    const Environment *bounds_in = nullptr;
    Type *next = nullptr; /* the scope's next projected one */
};

struct Type {
    enum class Kind : uint8_t {
        Bool,
        Character,
        Integer,
        Float,
        Str,
        Never,
        Tuple, /* arguments; none: () */
        Array,
        Slice,
        Reference,
        Pointer,
        Adt,        /* of arguments */
        Function,   /* a fn pointer: arguments to element */
        Definition, /* the type of a function's name: its instance for the
                       arguments (its impl's, then its own; a trait's
                       function: Self, the trait's, then its own) */
        Parameter,
        Unknown,
    };
    enum class Unknown : uint8_t { Any, Integer, Float };
    Kind kind = Kind::Never;
    bool is_signed = false;
    bool is_size = false; /* isize, usize */
    bool is_mutable = false;
    uint8_t bits = 0;
    Unknown unknown = Unknown::Any;
    bool has_unknown = false;
    bool has_parameter = false;
    /* how many types it is written with, at most most_parts */
    static constexpr uint32_t most_parts = 1u << 30;
    uint32_t parts = 1;
    uint64_t length = 0;
    Type *element = nullptr;
    List<Type *> arguments;
    Adt *adt = nullptr;
    Function *function = nullptr;
    /* what an unknown was found to be */
    Type *found = nullptr;
    uint32_t serial = 0; /* an unknown's, by when it was made */
    TypeParameter *parameter = nullptr;

    Type *next_of_hash = nullptr;
    Layout *layout = nullptr;
    bool is_laying_out = false;
    /* a definition's symbol in the object, and the instance whose lowering
       asked for it first (lower.cpp) */
    uint32_t symbol = 0;
    const Type *asked_by = nullptr;

    bool is(Kind k) const
    {
        return kind == k;
    }
    bool is_unit() const
    {
        return kind == Kind::Tuple && arguments.empty();
    }
    /* nothing is known of it, not even that it is a number */
    bool is_open() const
    {
        return kind == Kind::Unknown && unknown == Unknown::Any;
    }
    bool is_unsized() const
    {
        return kind == Kind::Str || kind == Kind::Slice ||
               (kind == Kind::Parameter && parameter->may_be_unsized);
    }
    bool is_number() const
    {
        return kind == Kind::Integer || kind == Kind::Float ||
               (kind == Kind::Unknown && unknown != Unknown::Any);
    }
    bool is_integral() const
    {
        return kind == Kind::Integer ||
               (kind == Kind::Unknown && unknown == Unknown::Integer);
    }
};

/* an integer type's least and greatest value, as its bits in 64 */
uint64_t integer_least(const Type &type);
uint64_t integer_greatest(const Type &type);

class TypeTable
{
  public:
    explicit TypeTable(Unit &crate_unit);

    Type *boolean, *character, *str, *never, *unit_type;
    Type *i32, *u8, *u32, *isize, *usize, *f32, *f64;

    Type *integer(uint8_t bits, bool is_signed, bool is_size = false);
    /* bool, u8, f64, str, ...; null: not a type's name */
    /* the language's own type of the name, or null; one of 128 bits is not
       supported yet outside core (Program::language_type) */
    Type *named(Name name);
    Type *tuple(List<Type *> elements);
    Type *array(Type *element, uint64_t length);
    Type *slice(Type *element);
    Type *reference(Type *element, bool is_mutable);
    Type *pointer(Type *element, bool is_mutable);
    Type *adt(Adt *of, List<Type *> arguments);
    Type *function(List<Type *> parameters, Type *result);
    Type *definition(Function *of, List<Type *> arguments);
    Type *unknown(Type::Unknown kind = Type::Unknown::Any);

    /* t, or what it was found to be, as far as its outermost part */
    static Type *known(Type *t);
    Type *parameter(const TypeParameter &of);
    /* t with the types its parameters stand for */
    Type *erase(Type *t);
    /* t with everything found put in.  defaults: a number nothing decides is
       an i32 or f64 (reference.expressions.literal) */
    Type *resolve(Type *t, bool defaults);
    /* makes a and b the same type by finding their unknowns; false: they
       differ (some may have been found) */
    bool unify(Type *a, Type *b);
    /* what was found since a mark is unknown again */
    /* whether an unknown made before the serial was found since mark(): to be
       more than another unknown that stands for as little */
    bool found_older(size_t since, uint32_t serial) const;
    uint32_t serial() const
    {
        return next_serial;
    }
    size_t mark() const
    {
        return trail.size();
    }
    void undo(size_t to);
    /* what was found since the mark, to be found again after undo() */
    struct Found {
        Type *variable = nullptr, *to = nullptr;
    };
    List<Found> found_since(size_t since);
    void find_again(const List<Found> &found);

    void spell(Type *t, OwnedArray<char> &out);
    /* Type: Trait<A> */
    void spell(const TraitRef &t, OwnedArray<char> &out);

  private:
    Type *make(const Type &from);
    void bind(Type *variable, Type *to);
    bool contains(Type *t, const Type *variable);
    void write(OwnedArray<char> &out, const char *text);
    void write(OwnedArray<char> &out, Name name);
    void write_list(List<Type *> list, OwnedArray<char> &out);

    Unit &unit;
    static constexpr size_t bucket_count = 1024;
    List<Type *> buckets;
    OwnedArray<Type *> trail;
    uint32_t next_serial = 0;
};

/* a type's text for a message, freed with it */
class Spelled
{
  public:
    Spelled(TypeTable &types, Type *t)
    {
        types.spell(types.resolve(t, false), text);
        text.append('\0');
    }
    Spelled(TypeTable &types, const TraitRef &t)
    {
        types.spell(t, text);
        text.append('\0');
    }
    const char *c_str() const
    {
        return text.data();
    }

  private:
    OwnedArray<char> text;
};

} // namespace rust
#endif
