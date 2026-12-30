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

namespace rust
{

/* a variant's fields as laid out */
struct FieldLayout {
    Type *type = nullptr;
    uint64_t offset = 0;
};

/* a scalar in a type that has only the values from first to last, wrapping
   around: a bool, a reference, an enum's tag */
struct Niche {
    uint64_t offset = 0;
    codegen::gen::Scalar scalar = codegen::gen::Scalar::Ptr;
    /* two U64: a NonZeroU128, which is not 0 */
    bool is_wide = false;
    uint64_t first = 0, last = UINT64_MAX;

    uint64_t mask() const
    {
        constexpr uint32_t bits_per_byte = 8;
        const uint64_t size = codegen::gen::scalar_size(scalar);
        if (size == sizeof(uint64_t))
            return UINT64_MAX;
        return (uint64_t{1} << (bits_per_byte * size)) - 1;
    }
    /* how many values it never has */
    uint64_t count() const
    {
        return (first - last - 1) & mask();
    }
    uint64_t end() const
    {
        const uint64_t size = codegen::gen::scalar_size(scalar);
        if (is_wide)
            return offset + 2 * size;
        return offset + size;
    }
};

/* in which order fields are placed */
enum class FieldOrder : uint8_t {
    Declared,
    AlignedFirst, /* the least padding: behind nothing */
    AlignedLast,  /* ... behind a tag */
    KeepsLast,    /* AlignedFirst, but for the last: it may have no size */
};

struct Layout {
    uint64_t size = 0;
    uint32_t align = 1;
    /* the most a field is aligned, of a packed type; else 0 */
    uint32_t packed = 0;
    /* a tuple's or struct's fields; an enum's variants in order */
    List<List<FieldLayout>> variants;
    /* it, or the part of it, that has more bytes than an object may; the size
       is not one then */
    Type *too_big = nullptr;
    /* what an enum around it may use */
    Niche niche;
    /* an enum without a tag: its largest variant has a scalar, `tag`, that is
       never some values, and those are the other variants, from first_empty
       on */
    bool is_tagless = false;
    /* an enum that is its variant `largest` alone, without a tag: no value of
       another one can be made */
    bool is_single = false;
    /* what an enum's tag is stored as: Adt::tag, or wider where there is room */
    codegen::gen::Scalar own_tag = codegen::gen::Scalar::U8;
    /* of the fields that leave as many values the last one is `niche` */
    bool is_at_end = false;
    Niche tag;
    uint64_t first_value = 0;
    uint32_t largest = 0, first_empty = 0, empty_count = 0;

    /* the enum may be its n-th variant, as far as its size says */
    bool may_be(uint32_t n) const
    {
        return !is_single || n == largest;
    }
    /* what tag is in a variant that is not the largest */
    uint64_t value_of(uint32_t variant) const
    {
        return (first_value + variant - first_empty) & tag.mask();
    }
    /* the variant whose tag is value */
    uint32_t variant_at(uint64_t value) const
    {
        if (is_single)
            return largest;
        const uint64_t number = (value - first_value) & tag.mask();
        if (number < empty_count)
            return first_empty + static_cast<uint32_t>(number);
        return largest;
    }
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

/* from a place to a field of it, or to what it points to */
struct PlaceStep {
    bool is_dereference = false;
    uint32_t field = 0;
    Type *type = nullptr; /* of the place it leads to */

    bool leads_as(const PlaceStep &other) const
    {
        return is_dereference == other.is_dereference && field == other.field;
    }
};

struct Capture {
    /* the place: a variable, or what the steps lead to from there */
    Local *local = nullptr;
    List<PlaceStep> steps;
    /* the place in the closure's body: the variable, if it is captured whole */
    Local *held = nullptr;
    Use use = Use::Read;
    /* where the closure uses it */
    Location at;
    /* a `&mut T` of which it changes only the T: nobody else has it, but it is
       not borrowed as mutable */
    bool is_unique = false;
    /* the place's type, or a reference to it */
    Type *type = nullptr;
    bool is_reference = false;
};

/* the type of a closure in one instance of the function it is written in */
/* for a hash of what types and items are, each at one address */
uint64_t address_of(const void *p);

struct ClosureType {
    Expression *expression = nullptr;
    /* the function's instance, or the constant whose value has it */
    Type *in = nullptr;
    const Constant *constant = nullptr;
    Type *outer = nullptr; /* the closure it is written in */
    uint32_t number = 0;   /* among those in it */
    List<Type *> parameters;
    Type *result = nullptr;
    /* a coroutine's: what it gives each time it stops, and what `yield` is
       then.  result is what it ends with */
    Coroutine coroutine = Coroutine::None;
    Type *yielded = nullptr, *resumed = nullptr;
    /* ... where its captures are, and the number that says where it goes on;
       both are known before its body is made, its size is not */
    List<FieldLayout> placed;
    uint64_t state = 0;
    codegen::gen::Scalar state_scalar{};
    uint32_t stops = 0; /* how many places it stops at, or more */
    bool is_made = false;
    /* what is found once its body's types are known */
    bool has_captures = false;
    bool is_walked = false; /* they are being found */
    List<Capture> captures;
    bool is_erased = false; /* ... and are those of the instance */
    /* an async closure's: Program::once_made(), and the function that makes
       one */
    Type *once = nullptr;
    uint32_t once_symbol = 0;
    bool is_once = false; /* it is one's `once` */
    /* the bound on what it is written as the argument for, Fn(A) -> B, and what
       its names are; null: there is none, or it is not known */
    const Path *bound = nullptr;
    const Environment *bound_in = nullptr;
    /* that of the predicate that has it: for<'a> F: Fn(&'a u8) */
    List<LifetimeParameter> bound_binder;
    /* it is written for a dyn Fn or a fn, whose lifetimes are not known */
    bool has_wanted = false;
    /* ... or something else that says what it takes, but not of lifetimes */
    bool is_unsure = false;
    bool is_flow_checked = false;
    /* Read: it is Fn; Write: FnMut; Move: FnOnce.  At most `most`, which is
       what it is written as the argument for: a body that needs more is wrong
       itself (check_moves) */
    Use use = Use::Read;
    Use most = Use::Move;
    bool is_most = false;         /* a bound says which of them it is */
    Type *next = nullptr;         /* Expression::closure_types */
    Type *next_pointed = nullptr; /* Variant::pointed */
};

/* what a generic's body knows of its T, of Self in a trait, or of a type of
   such a one's trait (T::Item): the bounds.  While an instance is checked it
   is a type of its own, whatever type it stands for there (none: not looked
   for yet); the lowering has only that one (TypeTable::erase) */
struct Bound;

struct TypeParameter {
    Name name;
    /* <T as from>::name; none: a parameter */
    TraitRef from;
    List<Type *> own; /* name's own arguments */
    Type *stands_for = nullptr;
    /* a const parameter's type */
    Type *constant = nullptr;
    bool is_self = false;
    bool may_be_unsized = false;
    List<Path *> bounds;
    const Environment *bounds_in = nullptr;
    /* what says that the T of from has the trait */
    const Bound *by = nullptr;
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
        Array, /* of element, its length a Constant in arguments */
        Slice,
        Reference,
        Pointer,
        Adt,        /* of arguments */
        Function,   /* a fn pointer: arguments to element */
        Definition, /* the type of a function's name: its instance for the
                       arguments (its impl's, then its own; a trait's
                       function: Self, the trait's, then its own) */
        Parameter,
        Closure,
        Opaque, /* a function's `impl A`, the length-th, for its arguments */
        Object, /* dyn A<B, C = D>: trait's arguments but Self, then its
                     types (Program::object_types) */
        /* a const parameter's value, of type element: length, a variant's
           number or how many elements there are, and the parts of it
           (Constants too) as arguments */
        Constant,
        Unknown,
    };
    enum class Unknown : uint8_t { Any, Integer, Float };
    Kind kind = Kind::Never;
    bool is_signed = false;
    bool is_size = false; /* isize, usize */
    bool is_mutable = false;
    Convention convention; /* a fn pointer's */
    uint8_t bits = 0;
    Unknown unknown = Unknown::Any;
    bool has_unknown = false;
    /* RegionTable::formed() asks nothing of it, as deep in another type as this
       or deeper; 255: not known.  (the second: where it is known to be so) */
    std::array<uint8_t, 2> formed_quietly = {255, 255};
    bool has_parameter = false;
    bool has_closure = false;
    /* how many types it is written with, at most most_parts */
    static constexpr uint32_t most_parts = 1u << 30;
    static constexpr uint8_t wide_bits = 128;
    uint32_t parts = 1;
    /* a definition's, if it is an instance that is made: what it checks, one
       of Unit::checks (CrateLowering::with_checks) */
    uint32_t checks = 0;
    /* ... it does each lane of a vector alone, for a constant's evaluation */
    bool is_by_lanes = false;
    uint64_t length = 0;
    Type *element = nullptr;
    List<Type *> arguments;
    Adt *adt = nullptr;
    Function *function = nullptr;
    /* an object's; null: only auto traits */
    const Trait *trait = nullptr;
    /* ... and those: dyn A + Send, each once and in the names' order */
    List<const Trait *> autos;
    /* what an unknown was found to be */
    Type *found = nullptr;
    uint32_t serial = 0; /* an unknown's, by when it was made */
    TypeParameter *parameter = nullptr;
    ClosureType *closure = nullptr;

    Layout *layout = nullptr;
    bool is_laying_out = false;
    /* what has no size at its end (Program::unsized_tail) */
    std::optional<Type *> tail;
    /* whether it, or a part of it, has a destructor (Program::needs_drop) */
    std::optional<bool> needs_drop;
    /* ... that is waited for in an async body (Program::awaits_drop) */
    std::optional<bool> awaits_drop;
    /* whether what is dropped with it is of ever larger types; false while
       that is found (Program::drops_endlessly) */
    std::optional<bool> drops_endlessly;
    /* whether a part of it is an UnsafeCell (Program::has_cell) */
    std::optional<bool> has_cell;
    /* a definition's symbol in the object, and the instance whose lowering
       asked for it first (lower.cpp) */
    uint32_t symbol = 0;
    /* the function that is called with where the call is behind its arguments:
       #[track_caller] */
    uint32_t tracked_symbol = 0;
    uint32_t drop_symbol = 0; /* of the function that drops one */
    /* an associated constant's value, once it is run (0: it has no bytes) */
    uint32_t value_symbol = 0;
    enum class Value : uint8_t { None, Running, Known };
    Value value = Value::None;
    const Type *asked_by = nullptr;
    bool has_asker = false;
    /* whether it has no values, once that is asked of the whole type */
    enum class Inhabited : uint8_t { Unasked, Yes, No };
    Inhabited inhabited = Inhabited::Unasked;
    /* a definition's: the types behind its opaque ones, found by its body */
    List<Type *> hidden;
    /* ... the same while that is checked, as the body has them */
    List<Type *> unerased;
    bool is_revealing = false;
    /* an opaque type's: where its bounds are written */
    const Environment *bounds_in = nullptr;

    bool is_coroutine() const
    {
        return kind == Kind::Closure && closure->coroutine != Coroutine::None;
    }
    bool is(Kind k) const
    {
        return kind == k;
    }
    bool is_unit() const
    {
        return kind == Kind::Tuple && arguments.empty();
    }
    /* an opaque type's, as its function's result has it */
    const TypeSyntax &opaque_syntax() const
    {
        return *function->opaques[static_cast<uint32_t>(length)];
    }
    /* no more is known of it than its bounds */
    bool is_bounded() const
    {
        return kind == Kind::Parameter || kind == Kind::Opaque ||
               kind == Kind::Object;
    }
    /* nothing is known of it, not even that it is a number */
    bool is_open() const
    {
        return kind == Kind::Unknown && unknown == Unknown::Any;
    }
    bool is_unsized() const
    {
        return kind == Kind::Str || kind == Kind::Slice ||
               kind == Kind::Object ||
               (kind == Kind::Parameter && parameter->may_be_unsized);
    }
    bool is_number() const
    {
        return kind == Kind::Integer || kind == Kind::Float ||
               (kind == Kind::Unknown && unknown != Unknown::Any);
    }
    /* an f16, whose value is its bits: it is calculated as an f32 */
    bool is_half() const
    {
        return kind == Kind::Float && bits == 16;
    }
    /* what stands where a const parameter does, not a type */
    bool is_constant() const
    {
        return kind == Kind::Constant ||
               (kind == Kind::Parameter && parameter->constant);
    }
    /* of 128 bits: two words in memory, not a scalar */
    bool is_wide() const
    {
        return kind == Kind::Integer && bits == wide_bits;
    }
    /* an f128, which is in memory as well (lower-quads.cpp) */
    bool is_quad() const
    {
        return kind == Kind::Float && bits == wide_bits;
    }
    bool is_integral() const
    {
        return kind == Kind::Integer ||
               (kind == Kind::Unknown && unknown == Unknown::Integer);
    }
};

/* an integer type's least and greatest value */
Bits integer_least(const Type &type);
Bits integer_greatest(const Type &type);

class Program;

class TypeTable
{
  public:
    TypeTable(Unit &crate_unit, Program &crate_program);

    Type *boolean, *character, *str, *never, *unit_type;
    Type *i32, *u8, *u32, *isize, *usize, *f16, *f32, *f64, *f128;

    Type *integer(uint8_t bits, bool is_signed, bool is_size = false);
    /* bool, u8, f64, str, ...; null: not a type's name */
    Type *named(Name name);
    Type *tuple(List<Type *> elements);
    Type *array(Type *element, Type *length);
    Type *array(Type *element, uint64_t length)
    {
        return array(element, constant(usize, length));
    }
    Type *constant(Type *of, Bits value);
    /* ... one that has parts */
    Type *constant_of_parts(Type *of, uint64_t number, List<Type *> parts);
    /* the number a constant is */
    static Bits bits_of(const Type &constant);
    Type *slice(Type *element);
    Type *reference(Type *element, bool is_mutable);
    Type *pointer(Type *element, bool is_mutable);
    Type *adt(Adt *of, List<Type *> arguments);
    void write(OwnedArray<char> &out, Name name);
    Type *function(List<Type *> parameters, Type *result,
                   Convention convention);
    Type *definition(Function *of, List<Type *> arguments);
    /* the instance that checks what Unit::checks has there */
    Type *with_checks(const Type &definition, uint32_t checks);
    /* the instance that uses no vector registers */
    Type *by_lanes(const Type &definition);
    Type *closure(const ClosureType &of);
    /* (autos in any order) */
    Type *object(const Trait *of, List<Type *> arguments,
                 List<const Trait *> autos = {});
    /* a `dyn A + Send` as `dyn A` */
    Type *without_autos(Type *object);
    Type *opaque(Function *of, List<Type *> arguments, uint32_t number);
    Type *unknown(Type::Unknown kind = Type::Unknown::Any);

    /* t, or what it was found to be, as far as its outermost part */
    static Type *known(Type *t);
    Type *parameter(const TypeParameter &of);
    /* t with the types its parameters stand for */
    Type *erase(Type *t);
    /* t with `to` in the place of `from` */
    Type *replaced(Type *t, const Type *from, Type *to);
    /* t with everything found put in.  defaults: a number nothing decides is
       an i32 or f64 (reference.expressions.literal) */
    Type *resolve(Type *t, bool defaults);
    /* makes a and b the same type by finding their unknowns; false: they
       differ (some may have been found) */
    /* (a difference that is dropped is a wrong type that nobody reports) */
    /* the one type that is as given */
    Type *make(const Type &given);
    [[nodiscard]] bool unify(Type *a, Type *b);
    bool unify_revealed(Type *a, Type *b);
    uint32_t revealed_in_a_row = 0;
    bool contains(Type *t, const Type *variable);
    static bool is_same(const Type *a, const Type *b);
    /* ... or with others in the same places; names: the unknowns of both so
       far, a's and b's in turn */
    static bool is_renamed(const Type *a, const Type *b,
                           OwnedArray<const Type *> &names);
    static uint64_t hash_of(const Type *t);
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
    /* between two items, whose bodies are done with: the types with unknowns are
       given back, once there are many.  All that is left of a body has none */
    void forget_open();
    /* what was found since the mark, to be found again after undo() */
    struct Found {
        Type *variable = nullptr, *to = nullptr;
    };
    List<Found> found_since(size_t since);
    void find_again(const List<Found> &found);

    void spell(Type *t, OwnedArray<char> &out);
    void spell_principal(const Type &t, OwnedArray<char> &out);
    /* ... as core::any::type_name does, with the paths of its names */
    void spell_paths(Type *t, OwnedArray<char> &out);
    /* ... but for the name of the crate that is compiled */
    void spell_in_crate(Type *t, OwnedArray<char> &out);
    /* Type: Trait<A> */
    void spell(const TraitRef &t, OwnedArray<char> &out);

  private:
    void bind(Type *variable, Type *to);
    void write(OwnedArray<char> &out, const char *text);
    void write_list(List<Type *> list, OwnedArray<char> &out);
    void spell_parts(const Type &constant, OwnedArray<char> &out);
    List<Type *> without_defaults(const Type &t);
    void write_lifetimes(uint32_t count, OwnedArray<char> &out);
    void write_function(const Function &f, OwnedArray<char> &out);
    void write_module(const Module *m, OwnedArray<char> &out);
    void write_closure(const Type &t, OwnedArray<char> &out);

    bool writes_paths = false;
    bool omits_own_crate = false;

    Unit &unit;
    Program &program;
    void name_type(const char *name, Type *type);

    struct NamedType {
        Name name;
        Type *type = nullptr;
    };
    OwnedArray<NamedType> named_types;

    /* a type without unknowns, by its content */
    struct Interned {
        Type *type;
        uint64_t hashed() const;
        bool operator==(const Interned &other) const;
    };
    OwnedSet<Interned> interned;
    OwnedArray<Type *> trail;
    Pool open_types; /* the types with unknowns */
    uint32_t open_count = 0;
    uint32_t next_serial = 0;
};

/* a type's text for a message, freed with it */
class Spelled
{
  public:
    Spelled(TypeTable &types, Type *t)
    {
        types.spell(types.resolve(t, false), text);
        text.push_back('\0');
    }
    Spelled(TypeTable &types, const TraitRef &t)
    {
        types.spell(t, text);
        text.push_back('\0');
    }
    const char *c_str() const
    {
        return text.data();
    }

  private:
    OwnedArray<char> text;
};

/* how a value of a t that is one number, bool, char or address is kept */
codegen::gen::Scalar scalar_of(const Type &t);
bool is_integer(const Type &t);
/* an integer or a float */
bool is_arithmetic(const Type &t);

/* the bits of the f16 nearest to a number, and what such bits are */
uint16_t half_of(double value);
double of_half(uint16_t half);

} // namespace rust
#endif
