/*
 * syntax.h: a Rust crate's tokens and syntax tree.
 *
 * Every node lives in the unit's Pool until the crate is compiled.  An
 * expression, a pattern and a local also hold what the checker found out
 * about them (their `result` fields): a function's body is checked and then
 * lowered once per instance, and each check overwrites the one before
 * (check.cpp).
 */
#ifndef VCC_FRONTEND_RUST_SYNTAX_H
#define VCC_FRONTEND_RUST_SYNTAX_H

#include "features.h"

namespace rust
{

/* an integer, a bool or a character as the compiler knows it: extended from
   its type's width by its signedness */
using Bits = common::UInt128;
using SignedBits = common::Int128;

/* an interned identifier; 0: none */
struct Name {
    uint32_t id = 0;
    explicit operator bool() const
    {
        return id != 0;
    }
    bool operator==(const Name &) const = default;
};

/* a byte of one of the crate's texts (Unit) */
struct Location {
    uint32_t at = 0;
    /* the macro call whose macro wrote it there (Unit::expansions); 0: none */
    uint32_t expansion = 0;
};

/* a fixed run of elements in the pool */
template <class T> struct List {
    T *items = nullptr;
    uint32_t count = 0;
    T *begin() const
    {
        return items;
    }
    T *end() const
    {
        return items + count;
    }
    T &operator[](uint32_t i) const
    {
        return items[i];
    }
    bool empty() const
    {
        return count == 0;
    }
};

/* the heap's, and huge pages for a pool that has grown: the library's syntax is
   hundreds of megabytes, and a fault for each small page of it took a fifth of a
   short program's compilation */
class PoolMemory : public NodeMemory
{
  public:
    static size_t next_block(size_t taken, size_t usual)
    {
        if (taken < large)
            return usual;
        return large;
    }
    static void *allocate(size_t bytes)
    {
        if (bytes != large || image_region)
            return NodeMemory::allocate(bytes);
        void *made = port::memory_map(bytes);
        if (!made)
            common::out_of_memory();
        port::memory_advise_huge(made, bytes);
        return made;
    }
    static void release(void *p, size_t bytes)
    {
        if (bytes != large || ImageRegion::has(p))
            NodeMemory::release(p);
        else
            port::memory_unmap(p, bytes);
    }

  private:
    static constexpr size_t large = size_t{2} * 1024 * 1024;
};

/* memory for the nodes, given back all at once */
struct Pool
    : public common::Owned<common::BlockArena<size_t{64} * 1024, PoolMemory>> {
    template <class T> T *make()
    {
        return new (common::OwnedPlacement{}, allocate(sizeof(T))) T{};
    }
    template <class T> T *made(const T &from)
    {
        return new (common::OwnedPlacement{}, allocate(sizeof(T))) T{from};
    }
    template <class T> List<T> list(const T *from, uint32_t count)
    {
        List<T> made;
        if (!count)
            return made;
        made.items = static_cast<T *>(allocate(sizeof(T) * count));
        made.count = count;
        for (uint32_t i = 0; i < count; i++)
            made.items[i] = from[i];
        return made;
    }
    template <class T> List<T> list(const OwnedArray<T> &from)
    {
        return list(from.data(), static_cast<uint32_t>(from.size()));
    }
    /* a, b and c in one, ended by a NUL */
    const char *text(const char *a, size_t a_length, const char *b,
                     size_t b_length, const char *c);
};

/* ---- tokens ---- */

enum class TokenKind : uint8_t {
    End,
    Identifier,
    Lifetime,
    Integer,
    Float,
    String,
    ByteString,
    CString,
    Character,
    Byte,
    /* around what a macro's fragment matched (macros.h) */
    OpenGroup,
    CloseGroup,
    /* $crate */
    DollarCrate,
    /* punctuation, in the order of token_spelling()'s table */
    LeftParenthesis,
    RightParenthesis,
    LeftBrace,
    RightBrace,
    LeftBracket,
    RightBracket,
    Comma,
    Semicolon,
    Colon,
    PathSeparator,
    Dot,
    DotDot,
    DotDotDot,
    DotDotEqual,
    Arrow,
    FatArrow,
    Hash,
    Dollar,
    Question,
    At,
    Tilde,
    Not,
    Equal,
    EqualEqual,
    NotEqual,
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
    Plus,
    Minus,
    Star,
    Slash,
    Percent,
    Caret,
    And,
    Or,
    AndAnd,
    OrOr,
    ShiftLeft,
    ShiftRight,
    PlusEqual,
    MinusEqual,
    StarEqual,
    SlashEqual,
    PercentEqual,
    CaretEqual,
    AndEqual,
    OrEqual,
    ShiftLeftEqual,
    ShiftRightEqual,
    /* keywords */
    As,
    Break,
    Const,
    Continue,
    Crate,
    Else,
    Enum,
    Extern,
    False,
    Fn,
    For,
    If,
    Impl,
    In,
    Let,
    Loop,
    Match,
    Mod,
    Move,
    Mut,
    Pub,
    Ref,
    Return,
    SelfValue,
    SelfType,
    Static,
    Struct,
    Super,
    Trait,
    True,
    Type,
    Unsafe,
    Use,
    Where,
    While,
    Async,
    Await,
    Dyn,
    Count,
};
/* a punctuation's or keyword's text, or what a token of the kind is called */
const char *token_spelling(TokenKind kind);

enum class Fragment : uint8_t;
/* whether a blank follows a token: what its place says, or what the program of a
   procedural macro does */
enum class Spacing : uint8_t { OfPlace, Alone, Joint };

/* what a literal is */
struct Literal {
    Bits value = 0; /* an integer's or character's */
    double floating = 0;
    float single = 0;   /* the same as an f32: rounded once */
    List<uint8_t> text; /* a string's bytes */
};

inline constexpr Literal no_literal{};

/* (there are more of them than of anything else) */
struct Token {
    TokenKind kind = TokenKind::End;
    Fragment fragment{}; /* a group's */
    /* of the #[doc = "..."] that a comment is to a macro, at the comment */
    bool is_comment = false;
    bool is_raw = false; /* r#name */
    Spacing spacing = Spacing::OfPlace;
    /* a literal that is one no more: that is said already */
    bool is_wrong = false;
    bool is_too_large = false; /* an integer that has too many bits */
    Location at;
    uint32_t length = 0;
    Name name;   /* an identifier's or lifetime's */
    Name suffix; /* a literal's: u8, f32 */
    /* all of a literal or r#name that a program wrote (macro-server.h), which is
       not what is at its place; none: it is */
    Name written;
    const Literal *literal = &no_literal;
};
/* (a program has millions of them) */
static_assert(sizeof(Token) <= 40);

/* ---- syntax ---- */

struct Type;
struct Expression;
struct Pattern;
struct Path;
struct Block;
struct Adt;
struct Variant;
struct Function;
struct UnreadBody;
struct Implementation;
struct Constant;
struct Impl;
struct Trait;
struct Definitions;

/* reference.visibility: where an item or field may be named: anywhere, or in
   the module `in` and those inside it */
struct Module;
struct Import;
struct MacroCrate;
struct GlobDelegation;
struct Visibility {
    Module *in = nullptr;
    bool is_public() const
    {
        return !in;
    }
};

/* what --cfg says holds: name, or name = "value" */
struct Condition {
    Name name;
    bool has_value = false;
    List<uint8_t> value;
};

/* what --extern-env says: a variable, and its value with a 0 behind it */
struct Variable {
    std::string_view name;
    const char *value = nullptr;
};

/* what --remap-path-prefix says: what a path begins with, and what is written
   for that */
struct Remapping {
    std::string_view from, to;
};

/* a module, or a block, whose items hide those around it
   (reference.items.mod, .names.scopes.items) */
struct Module {
    Name name; /* a crate's too, for one that --extern names */
    Location at;
    Module *parent = nullptr; /* null: a crate's root */
    Visibility visibility;
    /* its names (names.cpp), by Definitions::next_in_module */
    Definitions *first = nullptr, *last = nullptr;
    /* the modules written in it and its `use`s, in their order (Unit::add) */
    Module *first_inner = nullptr, *last_inner = nullptr, *next_inner = nullptr;
    Import *first_import = nullptr, *last_import = nullptr;
    bool in_core = false;
    /* its crate's: in 2015 a path may begin at the crate's root, and until 2024
       a block's last temporaries outlive its variables */
    uint32_t edition = 2024;
    List<Name> features;             /* a root's, but for the library's */
    List<Name> tools;                /* a root's: #![register_tool(a)] */
    bool has_deref_patterns = false; /* a root's */
    bool has_fn_traits = false;
    /* its types' constants may name generic parameters (generic_const_exprs) */
    bool has_generic_constants = false;
    /* const parameters may be of a struct, `&str` and so on */
    bool has_structural_constants = false;
    /* a crate with #![feature(specialization)]: any of its impls may have more
       special ones */
    bool may_specialize = false;
    /* `where String: Copy` may be what is not so (trivial_bounds) */
    bool has_trivial_bounds = false;
    /* its type parameters may have no size unless they say so */
    bool has_no_implicit_bounds = false;
    /* a crate's: what --cfg says holds in it */
    List<Condition> conditions;
    /* ... what its functions check: one of Unit::checks */
    uint32_t checks = 0;
    /* ... and its files' names, in messages and in the program */
    List<Remapping> remappings;
    bool remaps_messages = true, remaps_program = true;
    /* ... the names that `extern crate a as b;` gives crates, everywhere in it
       (reference.names.preludes.extern) */
    Module *crates = nullptr;
    /* ... the crates that --extern-use says it uses; null: it may use all */
    Module *externs = nullptr;
    /* ... those that something in it names, and whether the program has it
       (loaded-crates.cpp) */
    List<Module *> crates_named;
    /* ... with those that they name in turn: whose impls it knows */
    List<Module *> crates_known;
    bool is_loaded = false;
    /* ... and what env!() has there, beside what the compiler was started with */
    List<Variable> variables;
    uint32_t inside = 0; /* Unit::nestings */
    /* ... its #[macro_use] extern crates, the last first */
    const MacroCrate *macro_crates = nullptr;
    bool allows_overflow = false; /* overflowing_literals, everywhere in it */
    /* a crate's, for the program and in messages, where `name` is only its among
       those of --extern; or none */
    Name crate_name;
    bool no_prelude = false; /* #![no_implicit_prelude], in its modules too */
    /* a crate with #![no_core]: it says itself what the language's items are.
       The library is there all the same, and the crate's `#[lang]` traits are
       names for the library's */
    bool has_own_core = false;
    /* #![no_std], of a crate's root */
    bool has_no_standard = false;
    /* a crate uses only those of a lower order; the library's have 0 */
    uint32_t order = 0;
    uint32_t recursion_limit = 128; /* #![recursion_limit = "128"] */
    bool is_block = false;
    const Block *block = nullptr; /* ... which it is of */
    Function *function = nullptr; /* ... the body of this one */
    /* a block's with items: how its items' symbols differ from others' */
    uint64_t number = 0;

    /* the module itself, for a block the one it is written in */
    Module *nearest()
    {
        Module *m = this;
        while (m->is_block)
            m = m->parent;
        return m;
    }
    Module *root()
    {
        Module *m = this;
        while (m->parent)
            m = m->parent;
        return m;
    }
    const Module *root() const
    {
        const Module *m = this;
        while (m->parent)
            m = m->parent;
        return m;
    }
    /* it is of the crate that is compiled: what another one has was checked
       when that was, and is made as far as it is used */
    bool is_compiled(const Module *crate) const
    {
        return !in_core && root() == crate;
    }
};

/* how a function is called, which the type of a pointer to it says
   (reference.types.fn-pointer) */
struct Convention {
    bool is_unsafe = false, is_c = false, is_variadic = false;
    bool is_unwinding = false; /* C's, and a panic may leave it: "C-unwind" */
    bool operator==(const Convention &) const = default;
};

struct Predicate;

/* 'a where it is named; no name: it is left out */
struct Lifetime {
    Name name;
    Location at;
};

/* 'a: 'b + 'c */
struct LifetimeParameter {
    Name name;
    Location at;
    List<Lifetime> bounds;
    bool may_dangle = false; /* #[may_dangle], of an impl of Drop */
    /* how often it is named; 2: more than once, or where `'_` cannot be */
    mutable uint8_t uses = 0;
};

struct FieldOffset;
struct TypeSyntax {
    enum class Kind : uint8_t {
        Path,
        Reference,
        Pointer,
        Array,
        Slice,
        Tuple,
        Never,
        Function,
        Opaque, /* a function's result: impl A + B */
        Object, /* dyn A + B: bounds */
        Inferred,
        Constant, /* a const generic's argument that is no path: length */
        Field,    /* core's `k#field_of(T, a)`: the type of a field */
        Primitive /* `use u32;`: the language's, whatever has its name */
    };
    Kind kind = Kind::Inferred;
    bool is_mutable = false;
    /* Inferred: an error says why there is none */
    bool is_wrong = false;
    Convention convention; /* a function's */
    Location at;
    Lifetime lifetime;              /* a reference's */
    List<LifetimeParameter> binder; /* for<'a> fn(&'a T) */
    List<Lifetime> outlives;        /* dyn A + 'a, impl A + 'a */
    /* impl A + use<'a, T>: all that it may name */
    bool has_captures = false;
    List<Lifetime> captures;
    Path *path = nullptr;
    TypeSyntax *element = nullptr; /* pointee, element; a function's result */
    Expression *length = nullptr;  /* an array's */
    List<TypeSyntax *> elements;   /* a tuple's, a function's parameters */
    /* of an opaque type: the function it is a result of, and the how manieth
       of Function::opaques it is */
    Function *function = nullptr;
    uint32_t number = 0;
    bool may_be_unsized = false;
    List<Path *> bounds;
    FieldOffset *field = nullptr; /* a Field's */
    List<Predicate> implied;      /* an opaque type's: impl A<Item: B> */
};

/* Iterator<Item = T>, and the result of Fn(A) -> T as its Output */
struct TypeBinding {
    Name name;
    Location at;
    List<TypeSyntax *> arguments; /* of LendingIterator<Item<T> = U> */
    List<Lifetime> lifetimes;
    TypeSyntax *type = nullptr;
    bool is_made = false; /* it is not written so: Fn(A) -> B */
};

struct PathSegment {
    Name name;
    Location at;
    bool has_arguments = false;
    bool is_parenthesized = false; /* Fn(A) -> B */
    bool names_result = false;     /* T::f(..): what it gives */
    List<Lifetime> lifetimes;
    List<TypeSyntax *> arguments;
    List<TypeBinding> bindings;
};

/* reference.const-eval.const-context: which calls a body or a bound is about.
   Maybe: `[const] A`, which has to be so where all of it is in a constant */
enum class Constness : uint8_t { Never, Maybe, Always };

struct Path {
    Location at;
    Constness constness = Constness::Never; /* a bound's: `const A` */
    /* where it is written */
    Module *scope = nullptr;
    /* ::std::fmt, and in 2015 what a `use` names */
    bool is_global = false;
    /* an `extern crate`'s: only a crate's name, or `self` */
    bool is_crate = false;
    /* the compiler's own, to an item that may be private */
    bool is_made = false;
    bool is_qualifier = false; /* the A of <T as A>::f */
    /* what a first segment `crate` is, if it was $crate: the macro's crate */
    Module *macro_crate = nullptr;
    /* <T>::f: the segments follow this type */
    TypeSyntax *of = nullptr;
    /* <T as Trait>::f */
    Path *as_trait = nullptr;
    /* a bound: for<'a> A<'a> */
    List<LifetimeParameter> binder;
    List<PathSegment> segments;
    const PathSegment &last() const
    {
        return segments[segments.count - 1];
    }
    Module *crate() const
    {
        if (macro_crate)
            return macro_crate;
        return scope->root();
    }
};

/* T: A + B = Default; const N: usize = 1 */
struct Generic {
    Name name;
    Location at;
    List<Path *> bounds;
    List<Lifetime> outlives;
    TypeSyntax *standard = nullptr;
    /* the feature that giving it a type asks for (stability.h) */
    Name unstable;
    TypeSyntax *constant = nullptr; /* a const parameter's type */
    bool may_be_unsized = false;    /* ?Sized */
    bool is_implicit = false;       /* a parameter's `impl A` */
    bool is_pointee = false;        /* #[pointee], for CoercePointee */
    bool may_dangle = false;        /* #[may_dangle], of an impl of Drop */
    /* `constant` names other parameters (generic_const_parameter_types) */
    bool is_dependent = false;
};

/* where Vec<T>: A + B; a parameter's own are in its Generic */
struct Predicate {
    TypeSyntax *type = nullptr;
    List<Path *> bounds;
    /* trait A: B<Item: C>: whatever has the trait A has it */
    bool is_implied = false;
    bool has_binder = false; /* for<'a> */
    List<LifetimeParameter> binder;
    List<Lifetime> outlives; /* T: 'a */
};

struct Generics : List<Generic> {
    List<LifetimeParameter> lifetimes;
    /* where 'a: 'b: beside the parameters' own */
    List<LifetimeParameter> orders;
    List<Predicate> predicates;
    /* one is there twice or misplaced, which is an error: nothing is said of
       those that are not used */
    bool is_wrong = false;
};

struct MacroRule;
struct MacroRules;

/* a variable of one instance of a function */
struct Owned;

struct Local {
    Name name;
    Location at;
    /* where its name is written: only a name of the same expansion is it */
    uint32_t expansion = 0;
    /* no variable, but where a macro is defined among them: what that writes
       may name those before (reference.macros-by-example.hygiene) */
    const MacroRules *macro = nullptr;
    /* no variable either, but where a block with items begins: those hide the
       variables before (reference.names.scopes) */
    const Module *block = nullptr;
    bool is_mutable = false;
    bool is_of_field = false; /* Pattern's */
    /* what a `move(value)` in a closure stands for: that has it, not a
       reference to it */
    bool is_moved_in = false;
    /* nothing but its name is written: it could be a variant's */
    bool is_plain = false;
    bool is_late = false; /* given a value after its `let` */
    /* something is wrong in its `let`: that its type is, is not said too */
    bool is_doubtful = false;
    /* it never changes, and is this number (known-panics.cpp) */
    bool is_known = false;
    Bits known = 0;
    /* what is done with it anywhere, for the lints (unused.cpp) */
    bool is_read = false, is_assigned = false, is_changed = false;
    bool is_reached = false;
    bool is_lent = false; /* a coroutine's: it is borrowed somewhere */
    Type *type = nullptr;
    /* the closure whose own it is, or null */
    const Type *closure = nullptr;
    /* its memory in the function made last that has it */
    codegen::gen::Value slot;
    /* (how long it is there, if it is a place without a size) */
    codegen::gen::Value length;
    uint32_t slot_of = 0;
    /* (which FunctionLowering::Room that is, from 1, and whose turn in it) */
    uint32_t room = 0, turn = 0;
    /* ... and its destructor there (lower-drops.cpp) */
    Owned *owned = nullptr;
    uint32_t owned_of = 0;
    /* its place in the graph made last that has it (flow.h) */
    uint32_t place = 0;
};

struct FieldPattern {
    Name name; /* a tuple's position when there is none */
    uint32_t position = 0;
    /* after `..`: counted from the last field, which is 1 */
    uint32_t from_end = 0;
    /* what `..` of a slice pattern stands for: `name @ ..` */
    bool is_rest = false;
    Location at;
    Pattern *pattern = nullptr;
};

struct Pattern {
    enum class Kind : uint8_t {
        Wildcard,
        Binding, /* name, name @ element */
        Literal, /* first */
        Range,   /* first ..= last, either may be missing */
        Reference,
        Tuple,
        Path,        /* a constant, a unit variant or struct */
        TupleStruct, /* path(fields) */
        Struct,      /* path { fields } */
        Slice,       /* [fields] */
        Or,
        Dereferenced, /* box element, deref!(element) */
    };
    Kind kind = Kind::Wildcard;
    bool is_mutable = false;  /* mut x */
    bool is_moved_in = false; /* Local's */
    bool by_reference = false;
    bool reference_mutable = false; /* ref mut x */
    bool has_rest = false;          /* a `..` among the fields */
    bool excludes_last = false;     /* a..b */
    bool is_rest = false;           /* name @ .. */
    /* Wildcard: written `!`, the pattern of what has no values */
    bool is_never = false;
    /* what is to the left of an `=`: it looks through no reference */
    bool is_assigned = false;
    bool is_of_field = false; /* `S { x }`: a field gives it its name */
    /* Dereferenced: not written (the feature deref_patterns) */
    bool is_implicit = false;
    Location at, name_at;
    Name name;
    Path *path = nullptr;
    Pattern *element = nullptr;
    Expression *first = nullptr, *last = nullptr;
    List<FieldPattern> fields;
    List<Pattern *> alternatives;
    /* lowering: the one alternative an arm with a guard tries now */
    static constexpr uint32_t every = UINT32_MAX;
    uint32_t tried = every;
    /* result: the type of what it is matched against, the references read
       through before (default binding modes), and what it stands for */
    Type *type = nullptr;
    /* the same before what `peeled` says */
    Type *whole = nullptr;
    uint32_t peeled = 0;
    bool binds_reference = false;
    Local *local = nullptr;
    Variant *variant = nullptr;
    Constant *constant = nullptr;
    /* Dereferenced: the function called; null: it is a Box */
    Type *callee = nullptr;
    /* ... for a constant that is no scalar: what matches its value */
    Pattern *known = nullptr;
    /* a literal's, constant's or range's first and last value: an integer's,
       bool's or char's bits */
    Bits low = 0, high = 0;
};

enum class Operator : uint8_t {
    Add,
    Subtract,
    Multiply,
    Divide,
    Remainder,
    And,
    Or,
    Xor,
    ShiftLeft,
    ShiftRight,
    Equal,
    NotEqual,
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
};
const char *operator_spelling(Operator op);
bool operator_compares(Operator op);
bool operator_shifts(Operator op);

struct FieldValue {
    Name name;
    Location at;
    Expression *value = nullptr;
};

/* whether p has a `!` that all it matches would have a value for */
bool matches_nothing(const Pattern &p);

struct Arm {
    Pattern *pattern = nullptr;
    Expression *guard = nullptr;
    Expression *body = nullptr;
    /* format_args!'s own: what it borrows ends with the statement */
    bool keeps_temporaries = false;
};

/* what a `for` goes through */
enum class LoopSource : uint8_t {
    Range,    /* a..b, a..=b and a.. written there */
    Elements, /* an array's, each a copy */
    References,
    Iterator, /* a type with an impl of Iterator: callee is its next */
};

/* a use of a value as another type (reference.coercions) */
enum class Adjustment : uint8_t {
    None,
    Read,          /* through `adjusted_count` references */
    Unsize,        /* &[T; N] as &[T], &T as &dyn Trait */
    FunctionValue, /* a function's name as a fn pointer */
    Diverges,      /* an expression of type ! as any type */
    Dereference,   /* &T as &Target by `steps`, then as Read */
    Share,         /* a Reborrow type as one it is CoerceShared to: its bits */
};

/* one overloaded dereference of a coercion: the references read through to
   its operand, and the deref or deref_mut that is called */
struct DereferenceStep {
    uint32_t reads = 0;
    Type *callee = nullptr;
};

struct Parameter {
    Pattern *pattern = nullptr;
    TypeSyntax *type = nullptr;
};

/* how a closure uses a variable of the function around it, the least first */
enum class Use : uint8_t { Read, Write, Move };

/* what a closure's body is, if it can stop in the middle: `async { }`,
   `gen { }`, `async gen { }`, and #[coroutine] || { } */
enum class Coroutine : uint8_t { None, Async, Gen, AsyncGen, Yielding };

/* offset_of!(of, a.b): each part a Field without a left */
struct FieldOffset {
    Location at;
    TypeSyntax *of = nullptr;
    List<Expression *> parts;
};

struct Assembly; /* assembly.h */

/* what few expressions have: closures, loops, `?`, asm!, offset_of! and constants */
struct ExpressionMore {
    FieldOffset *offset = nullptr;
    /* a Call that is asm! or the like */
    Assembly *assembly = nullptr;
    /* a closure's: for<'a> |x: &'a u8| -> u8 { *x } */
    bool has_binder = false;
    List<LifetimeParameter> binder;
    List<Parameter> parameters; /* a closure's */
    /* the others that `for` and `?` call: into_iter; from and from_error */
    std::array<Type *, 2> helpers{};
    /* a call by a bound AsyncFn, which gives what that trait's type is */
    const Trait *async_call = nullptr;
    /* the types of a closure in each instance of its function */
    Type *closure_types = nullptr;
    /* a coroutine's: the types of what it has where it stops, as they are in
       held_in, a function's instance or null */
    List<Type *> held;
    const Type *held_in = nullptr;
    bool is_held_known = false;
    /* a const { }'s data, in the instance of its function made last */
    uint32_t evaluated = 0;
    const Type *evaluated_for = nullptr;
    bool is_evaluated = false;
    /* a type's constant: how it is written */
    List<Token> written;
};
inline constexpr ExpressionMore no_more{};

struct Expression {
    enum class Kind : uint8_t {
        Integer, /* or an offset_of! */
        Float,
        Bool,
        Character,
        String,
        ByteString,
        CString,
        Path,
        Negate,
        Not,
        Dereference,
        Borrow,
        Box, /* box left: alloc's own syntax */
        Binary,
        LogicalAnd,
        LogicalOr,
        Assign,
        CompoundAssign,
        Cast,
        Call,
        MethodCall,
        Field,
        Index,
        Range,
        Tuple,
        Array,
        Repeat,
        Struct,
        Block,
        If,
        Let, /* a condition: let pattern = left */
        While,
        Loop,
        For,
        Match,
        Return,
        Break,
        Continue,
        Try,
        Closure,  /* |parameters| -> annotation { left } */
        Constant, /* const { left } */
        Await,    /* left.await */
        Yield,    /* yield left */
    };
    Kind kind = Kind::Tuple;
    Operator op = Operator::Add;
    bool is_mutable = false; /* &mut */
    bool is_unsafe = false;  /* unsafe { } */
    bool is_inclusive = false;
    bool is_parenthesized = false;
    bool is_arm = false;         /* all that a match's arm does */
    bool is_move = false;        /* a closure's */
    bool is_constant = false;    /* ... `const || a` */
    bool is_constructor = false; /* a closure made for one, which is so too */
    /* a closure's; one that is no coroutine is `async |a| { }` if its value is
       one that has_parameters_of it */
    Coroutine coroutine = Coroutine::None;
    bool has_parameters_of = false;
    bool is_whole_body = false; /* the coroutine that an async fn returns */
    bool is_static = false;     /* a coroutine's: it stays where it is */
    bool is_raw = false;        /* a Borrow that is &raw */
    /* (or the Break that is all of its body) */
    bool is_labeled_block = false; /* a Loop that is one */
    bool is_try_block = false;     /* ... that is `try { }`, or its Break */
    /* ... that is a function's body: what `return` and `?` in it leave */
    bool takes_returns = false;
    bool has_rest = false; /* a Struct's `..` without a value */
    bool is_if = false;    /* a Match that is an `if let`, until 2024 */
    /* its temporaries end with it, not with a statement around it */
    bool ends_temporaries = false;
    bool is_ascribed = false; /* its type is stated: it is not coerced */
    /* a const { } in what an `if`, && or || may not come to, whose value is
       made all the same */
    bool has_constant_block = false;
    bool is_wrong = false;     /* Token::is_wrong */
    bool is_too_large = false; /* Token::is_too_large */
    /* a Borrow of what its `sym` names, which no code takes */
    bool is_symbol = false;

    /* ... its result */
    Adjustment adjustment = Adjustment::None;
    /* a dereference that is not written: of a receiver, for a field */
    bool is_implicit = false;
    Constness called_from = Constness::Never;
    /* the place that `=` gives a value */
    bool is_assigned = false;
    /* a method's receiver is borrowed for it, as a slice if unsized */
    bool borrows = false, borrows_mutable = false, unsizes = false;
    /* of a loop: a break leaves it */
    bool broken = false;
    /* a Return that is a `become`: what is here goes before the call */
    bool is_tail = false;
    LoopSource source = LoopSource::Range;
    /* a &mut T used where a reference is wanted, or a value of a Reborrow type
       where one is: it is borrowed from, not moved */
    bool is_reborrowed = false;
    /* ... a &T: a closure captures what it refers to */
    bool is_lent_again = false;
    Use calls_by = Use::Read;   /* the callee of a call through a Fn trait */
    bool copies_callee = false; /* a call of a closure: of a copy of it */
    /* a temporary that lives as long as the variable of the `let` around it */
    bool is_extended = false;
    /* a place whose value moves away here (flow.cpp) */
    bool moves_away = false;
    /* in the branch of a constant's `if` that this instance does not take
       (Checker::mark_unreached) */
    bool is_unreached = false;
    /* a Closure that is #[track_caller] itself (Program::is_tracked_closure) */
    bool is_tracked = false;
    /* a Call of a value whose type is `&F`, by the impl that core has for that:
       the call of what is behind it is there */
    bool calls_reference = false;
    /* an If or a Match, whose branches may have such temporaries */
    bool may_keep = false;
    /* #[allow(overflowing_literals)]: an integer's is cut to its type */
    bool may_overflow = false;
    bool is_negated = false; /* a number after a minus sign */
    /* its operator has been said not to be there for what it is of */
    bool is_refused = false;
    /* a path to a number of the language's own, u8::MAX: it is in value or
       floating */
    bool is_known = false;
    /* a type's constant: require_direct() refused it */
    bool is_complex = false;
    bool is_of_type = false; /* gca!'s: a direct constant */
    uint32_t adjusted_count = 0;
    /* a field's index, and the references read through to reach it (a
       method's receiver, an indexed value too) */
    uint32_t field = 0;
    uint32_t peeled = 0;
    uint32_t peeled_as_written = 0;

    /* ---- larger ones: what is written ---- */
    Name name;            /* a field or method, a loop's label */
    Name suffix;          /* a literal's */
    float single = 0;     /* the same as an f32: rounded once */
    Location opened;      /* ... where its ( is, if it has one */
    Location at, name_at; /* (an Index's bracket) */
    Expression *left = nullptr, *right = nullptr, *third = nullptr;
    List<Expression *> items;
    Bits value = 0;
    double floating = 0;
    List<uint8_t> text;
    Path *path = nullptr;
    PathSegment *method = nullptr;
    TypeSyntax *annotation = nullptr;
    Pattern *pattern = nullptr;
    Block *block = nullptr;
    List<Arm> arms;
    List<FieldValue> fields;

    /* ... its result */
    Type *type = nullptr;
    List<DereferenceStep> steps;
    Type *adjusted = nullptr;
    Local *local = nullptr;
    Constant *constant = nullptr;
    Variant *variant = nullptr;
    /* the function a call calls, a Type of kind Definition */
    Type *callee = nullptr;
    /* a break's or continue's loop */
    Expression *loop = nullptr;
    /* a const parameter of a type that is no number: its value, a Constant */
    Type *known = nullptr;
    /* the rest, which most have not: null */
    ExpressionMore *its_more = nullptr;
    const ExpressionMore &more() const
    {
        if (its_more)
            return *its_more;
        return no_more;
    }
    ExpressionMore &add_more(Pool &pool)
    {
        if (!its_more)
            its_more = pool.make<ExpressionMore>();
        return *its_more;
    }

    /* all of its value is used: a Box<A> moves as it becomes a Box<dyn B> */
    bool is_whole() const
    {
        return adjustment == Adjustment::None ||
               adjustment == Adjustment::Unsize;
    }
};
/* (a program and its crates have millions of them) */
static_assert(sizeof(Expression) <= 352);

struct Statement {
    /* `super let`: its variables live as long as the block's value's
       temporaries would */
    bool is_super = false;
    Pattern *pattern = nullptr; /* a let's; null: an expression */
    TypeSyntax *annotation = nullptr;
    Expression *value = nullptr;
    Block *otherwise = nullptr; /* let ... else { } */
    /* no code: from here on macro_rules! has defined this */
    const MacroRules *defines = nullptr;
    bool has_semicolon = false;
    Location at;
};

struct Block {
    bool is_labeled = false; /* 'a: { } */
    /* its end is that of the tail's temporaries (edition 2024) */
    bool ends_tail = false;
    /* its value is the initializer of a `let`, and so are what its `super let`s
       bind */
    bool is_extended = false;
    Location at;
    /* of a function of core: what in it is not supported yet, an error only
       where the function is used */
    const char *refused = nullptr;
    Module *scope = nullptr;
    List<Statement> statements;
    Expression *tail = nullptr;
};

/* ---- items ---- */

enum class Intrinsic : uint8_t;
struct LaneIntrinsic;

/* #[test], and the attributes beside it (reference.attributes.testing) */
struct TestCase {
    bool panics = false;    /* #[should_panic] */
    List<uint8_t> expected; /* ... which prints this */
    bool is_ignored = false;
    List<uint8_t> reason;
};

/* where a function or static is in the object file, and which of several
   definitions of its name is taken */
struct Placement {
    bool is_weak = false;   /* #[linkage = "weak"] */
    bool is_kept = false;   /* #[used] */
    bool is_thread = false; /* #[thread_local]: each thread has its own */
    Name section;           /* #[link_section] */
    /* #[rustc_align], #[rustc_align_static]; 0: it does not say */
    uint32_t align = 0;
};

/* what #[eii] is on (parse-implementable.cpp): one of the two is there */
struct Implementable {
    Name name; /* its attribute's */
    Location at;
    bool is_unsafe = false; /* #[unsafe_eii]: to implement */
    /* #[eii_declaration(f)]: the foreign function, which is looked up when all
       is read */
    Name declared;
    Module *module = nullptr;
    Function *function = nullptr;
    Constant *constant = nullptr;
    /* null: its own body or value */
    const Implementation *implementation = nullptr;
    bool is_repeated = false; /* there are more, which is said */
};

/* an item with the attribute that an #[eii] made */
struct Implementation {
    Implementable *of = nullptr;
    Location at;
    bool is_unsafe = false;  /* #[unsafe(name)] */
    bool is_default = false; /* #[name(default)] */
    Function *function = nullptr;
    Constant *constant = nullptr;
};

/* reuse path { block }: a function that calls another (delegation.cpp) */
struct Delegation {
    Location at;            /* `reuse` */
    Path *path = nullptr;   /* the function called */
    Block *block = nullptr; /* its first argument, or null */
    Function *callee = nullptr;
    Trait *trait = nullptr; /* the path's, that the callee is of */
    bool is_made = false;
    bool is_wrong = false;
    bool is_of_glob = false; /* reuse Trait::* */
};

struct Function {
    bool is_default = false; /* an impl for less may replace it */
    /* no function, but a `type A = impl B`, whose opaque types are its */
    bool is_alias = false;
    /* ... the function whose body asked last which type that is */
    const Function *asked_by = nullptr;
    Name name;
    Location at;
    Location starts; /* its first word, behind the attributes */
    Generics generics;
    List<Parameter> parameters;
    TypeSyntax *result = nullptr; /* null: () */
    /* `async fn` and the like: it returns one, which takes its parameters by
       these patterns */
    Coroutine coroutine = Coroutine::None;
    List<Pattern *> taken;
    List<TypeSyntax *> opaques; /* the result's `impl A` */
    /* the instance that its body was checked for last */
    const Type *checked_for = nullptr;
    /* ... with the coroutines in it laid out: Checker::lay_out_coroutines() */
    const Type *prepared_for = nullptr;
    /* what moves in it has been looked at, for all instances */
    bool is_flow_checked = false;
    bool has_checked_lifetimes = false;
    /* what its body is read from when it is asked for, where that is late
       (is_read_late) */
    const UnreadBody *unread = nullptr;
    Block *body = nullptr;
    bool is_unsafe = false;
    bool is_constant = false;   /* const fn */
    bool is_promotable = false; /* &f() may live as long as the program */
    bool is_being_made = false; /* an instance of it is being lowered */
    bool is_c = false;          /* extern "C" */
    bool is_unwinding = false;  /* extern "C-unwind" */
    bool is_naked = false;      /* #[naked]: its body is a naked_asm! */
    bool is_text = false;       /* no function, but a global_asm! */
    bool is_variadic = false;
    /* an intrinsic whose body is only for the running program: a run of a
       constant has one of its own (evaluate.cpp) */
    bool has_other_in_constant = false;
    /* `ap: ...`: what binds the list, in a function with a body */
    Pattern *rest = nullptr;
    bool is_rest_refused = false;
    bool is_unfinished = false; /* its parameters had a syntax error */
    bool is_final = false;      /* a trait's, which no impl has its own of */
    bool is_internal = false;   /* of the library: known by its name alone */
    bool must_use = false;      /* #[must_use] */
    bool is_live = false;       /* it is used somewhere (dead-code.cpp) */
    bool never_panics = false; /* #[rustc_nounwind]: a panic ends the process */
    /* #[rustc_comptime]: only what is evaluated by the compiler calls it */
    bool is_compile_time = false;
    /* #[rustc_do_not_const_check]: it calls what a constant may not */
    bool is_unchecked = false;
    /* a panic goes from it to its caller */
    bool may_unwind() const
    {
        return (!is_c || is_unwinding) && !never_panics;
    }
    Convention convention() const
    {
        return {.is_unsafe = is_unsafe,
                .is_c = is_c,
                .is_variadic = is_variadic,
                .is_unwinding = is_unwinding};
    }
    Placement placement;
    bool was_safe = false; /* until edition 2024 */
    /* the library's: as the program says, not without checks */
    bool inherits_overflow = false;
    bool is_inline = false; /* #[inline]: made for each crate that uses it */
    bool returns_opaque() const
    {
        return coroutine != Coroutine::None || opaques.count;
    }
    /* its symbol, where that is not made of its path: #[no_mangle] */
    Name link_name;
    /* #[track_caller], its own or that of the trait's function it is for
       (Program::is_tracked) */
    bool is_tracked = false;
    /* #[target_feature], with what those imply */
    Features features = 0;
    /* #[rustc_legacy_const_generics(1, 2)]: its last generics are also given
       as the arguments 1 and 2 of a call, a bit for each */
    uint32_t constant_arguments = 0;
    /* ... and how many bits its value has, of this library's own; 0: what it
       may be is said in its body */
    uint32_t immediate_bits = 0;
    bool has_self = false;
    Module *module = nullptr;
    Visibility visibility; /* a trait's or its impl's: public */
    Intrinsic intrinsic{};
    const LaneIntrinsic *lanes = nullptr; /* Intrinsic::Lanes */
    Impl *impl = nullptr;
    Trait *trait = nullptr;         /* declared in this trait */
    const TestCase *test = nullptr; /* with --test alone */
    /* the associated constant this is the value of (Constant::function) */
    Constant *constant = nullptr;
    /* the next method or associated function of the same name */
    Function *same_name = nullptr;
    const Implementable *implementable = nullptr;
    Delegation *delegation = nullptr;
};

struct FieldSyntax {
    Name name;
    Location at;
    Visibility visibility; /* a variant's: public */
    TypeSyntax *type = nullptr;
    /* the type, while the crate is read (parse_crate) */
    List<Token> written;
    bool is_live = false; /* it is read somewhere (dead-code.cpp) */
};

struct Variant {
    enum class Shape : uint8_t { Unit, Tuple, Named };
    Name name;
    Location at;
    Shape shape = Shape::Unit;
    List<FieldSyntax> fields;
    Expression *discriminant = nullptr;
    bool is_numbering = false; /* that is being evaluated */
    int64_t value = 0;         /* its index, if Adt::has_wide_tag */
    common::UInt128 bits = 0;  /* the discriminant then */
    uint32_t index = 0;
    Adt *adt = nullptr;
    bool is_default = false; /* #[default] */
    bool is_live = false;    /* it is made somewhere (dead-code.cpp) */
    /* #[non_exhaustive]: it may have more fields, a struct's too */
    bool is_open = false;
    /* a syntax error among its fields: some are not known */
    bool is_unfinished = false;
    /* the closures made for it whose address is asked for, one of each type:
       ClosureType::next_pointed */
    Type *pointed = nullptr;
};

namespace derive
{
inline constexpr uint32_t Debug = 1, Clone = 2, Copy = 4, PartialEq = 8,
                          Eq = 16, PartialOrd = 32, Ord = 64, Default = 128,
                          Hash = 256, ConstParamTy = 512, CoercePointee = 1024,
                          From = 2048;
/* those that are written as an impl (parse-derives.cpp) */
inline constexpr uint32_t written =
    Default | Hash | ConstParamTy | CoercePointee | From;
} // namespace derive

/* #[repr(...)] (reference.type-layout.repr); every struct is laid out as C's */
struct Representation {
    bool is_c = false;
    Name number;         /* of an enum's discriminant */
    uint32_t align = 1;  /* at least */
    uint32_t packed = 0; /* a field's alignment at most; 0: its own */
    bool is_transparent = false;
    bool is_simd = false; /* repr(simd): lanes, in one field, an array */
    static constexpr uint32_t most_lanes = 32768;
    uint32_t lanes = most_lanes; /* at most, of an instance */
};

/* a trait where #[derive(...)] names it */
struct Derived {
    uint32_t flag = 0;
    Location at;
    bool is_constant = false; /* #[derive_const(...)] */
};

/* of a type's lifetimes and then its generics, by number: the first outlives the
   second, a lifetime */
struct ImpliedOutlives {
    uint32_t longer = 0, shorter = 0;
};

struct Adt {
    Name name;
    Location at;
    List<Derived> derived;
    Module *module = nullptr;
    Visibility visibility;
    bool is_enum = false;
    bool is_union = false;
    bool has_minor_destructor = false; /* #[rustc_insignificant_dtor] */
    /* #[fundamental]: of a type of this crate, it is this crate's too */
    bool is_fundamental = false;
    bool must_use = false; /* #[must_use] */
    bool must_not_suspend = false;
    bool is_open = false; /* #[non_exhaustive]: an enum with more variants */
    /* core's NonNull: Option<it> needs no tag */
    bool is_never_null = false;
    /* ... or what its one field may be */
    const Pattern *values = nullptr;
    uint32_t derives = 0;
    Representation representation;
    bool is_external = false; /* `extern { type A; }`: its size is not known */
    Generics generics;
    List<Variant> variants; /* a struct has one, of its own name */
    /* how it changes with each of its lifetimes and generics (variances.cpp),
       once has_variances for good */
    List<uint8_t> variances;
    bool has_variances = false;
    /* what its fields say of its generics (implied.cpp), once has_implied for
       good; implies_more: also of an associated type, which only they show */
    List<ImpliedOutlives> implied;
    bool has_implied = false, implies_more = false;
    uint32_t implied_round = 0; /* the walk that has been here */
    /* it is used, and by what is outside the crate (dead-code.cpp) */
    bool is_live = false, is_exposed = false;
    bool dumps_variances = false; /* they are reported */
    /* PhantomData, though it is not the library's */
    bool is_phantom = false;
    uint32_t varied_in = 0; /* VaryingAdts::round */
    /* an enum's discriminants: how they are kept, once numbered */
    bool is_numbered = false;
    codegen::gen::Scalar tag = codegen::gen::Scalar::U8;
    /* repr(i128): two words are its tag, and `tag` is of what variant that is */
    bool has_wide_tag = false;
    Location derived_at(uint32_t flag) const
    {
        for (const Derived &one : derived)
            if (one.flag == flag)
                return one.at;
        return at;
    }
    bool derives_constant(uint32_t flag) const
    {
        bool is_so = false;
        for (const Derived &one : derived)
            is_so = is_so || (one.flag == flag && one.is_constant);
        return is_so;
    }
};

/* An associated constant's value may differ by its impl's arguments: it is a
   function without parameters that returns it.  One of an impl without
   arguments is also checked and used as any other constant is */
/* a constant is evaluated, or not one, or its arithmetic overflows */
enum class Evaluation : uint8_t { Done, NotConstant, Overflow };

struct Constant {
    bool is_live = false;    /* it is used somewhere (dead-code.cpp) */
    bool is_default = false; /* an impl for less may replace it */
    Name name;
    Location at;
    bool is_block = false;   /* const { } among items */
    bool is_of_type = false; /* #[rustc_always_gca], = gca!(...) */
    bool is_static = false, is_mutable = false, is_external = false;
    bool is_safe = false; /* `safe static`, in an `unsafe extern` */
    /* an external one whose value is the address of what has its name */
    bool is_weak = false;
    Placement placement;
    Name link_name;
    Module *module = nullptr;
    Visibility visibility;
    TypeSyntax *annotation = nullptr;
    /* (null as well while it is unread: read_value) */
    Expression *value = nullptr;
    const UnreadBody *unread = nullptr;
    enum class State : uint8_t { Unchecked, Checking, Checked };
    State state = State::Unchecked;
    bool is_lowering = false; /* its value is */
    bool is_written = false;  /* ... it was: symbol, 0 if it has no bytes */
    /* Program::evaluate_constant's answer */
    bool is_evaluated = false, is_evaluating = false;
    bool is_refused = false; /* its value is wrong */
    Evaluation evaluation{};
    Bits bits = 0;
    Type *type = nullptr;
    uint32_t symbol = 0;
    Function *function = nullptr;
    /* the next associated constant of the same name */
    Constant *same_name = nullptr;
    const Implementable *implementable = nullptr;
    bool is_unsafe = false; /* ... whose use is */
};

/* (also an impl's `type Name = T;`, and without its type a trait's) */
struct Alias {
    bool is_live = false; /* it is used somewhere (dead-code.cpp) */
    Name name;
    Location at;
    Module *module = nullptr;
    Visibility visibility;
    Generics generics;
    TypeSyntax *type = nullptr;
    List<Path *> bounds;         /* of a trait's: type Name: A + B */
    bool may_be_unsized = false; /* ... + ?Sized */
    bool is_default = false;     /* default type, which an impl may replace */
    List<Lifetime> outlives;     /* ... : 'a */
    Function *opaque = nullptr;  /* what has the `impl A`s of its type */
    /* while its type is converted: 1 and Program::predicate_depth, how many
       such there are, one in another, and the innermost's arguments */
    struct Conversion {
        uint32_t depth = 0, count = 0;
        List<Type *> arguments;
    };
    Conversion converting;
    bool is_endless = false; /* that it is has been said */
};

/* a trait of core the compiler itself says who implements (program.cpp) */
enum class Marker : uint8_t {
    None,
    Always, /* Send, Sync, an auto trait */
    Sized,
    Copy,
    Callable,      /* Fn, FnMut, FnOnce */
    AsyncCallable, /* AsyncFn, AsyncFnMut, AsyncFnOnce */
    Reflected,     /* TryAsDynCompatible */
    Tuple,
    Unsize,
    Field, /* core::field::Field */
    FunctionPointer,
    Transmutable, /* TransmuteFrom */
    Integer,
    Signed,
    Unsigned,
    Float,
    Primitive, /* a number, bool, char, pointer or function */
    /* whose impl is made from its parts: a tuple, an array, a derive */
    EqualParts,
    TotalParts, /* Eq */
    CompareParts,
    OrderParts,
    CloneParts,
    DebugParts,
};

struct Trait {
    Name name;
    Location at;
    Module *module = nullptr;
    Visibility visibility;
    Generics generics;
    List<Path *> supertraits;
    List<Lifetime> outlives;
    List<Function *> functions;
    List<Alias *> types;
    List<Constant *> constants;
    Impl *first_impl = nullptr;
    bool is_alias = false; /* `trait A = B + C;` */
    /* it is used, and by what is outside the crate (dead-code.cpp) */
    bool is_live = false, is_exposed = false;
    Trait *stands_for = nullptr; /* the library's (Module::has_own_core) */
    bool must_use = false;       /* #[must_use] */
    bool must_not_suspend = false;
    bool may_overlap = false;    /* #[marker]: a type may have several impls */
    bool is_built_in = false;    /* only the compiler says what has it */
    bool is_fundamental = false; /* what has it says so for good */
    bool is_incoherent = false;  /* its impls may not all be there */
    /* that it is open which of two impls is meant has been reported */
    bool is_twin_refused = false;
    /* one of its impls is general (Impl::is_default) */
    bool is_specialized = false;
    bool has_unit = false;         /* the library writes its impl for () */
    bool is_auto = false;          /* `auto trait` */
    bool is_constant = false;      /* `const trait` */
    Impl *first_refusal = nullptr; /* impl !A for ... */
    Marker marker = Marker::None;
    enum class State : uint8_t { Unchecked, Checking, Checked };
    State state = State::Unchecked; /* no supertrait of itself */
};

struct Impl {
    Location at;
    bool is_compile_time = false; /* its functions are */
    Generics generics;
    TypeSyntax *self_type = nullptr;
    Path *trait_path = nullptr;
    Trait *trait = nullptr;
    List<Function *> functions;
    List<Alias *> types;
    List<Constant *> constants;
    Module *module = nullptr;
    Impl *next_of_trait = nullptr;
    /* another impl may be for some of the types that this one is for */
    bool is_default = false;
    /* `default impl`: only items for the more special ones */
    bool is_partial = false;
    bool is_negative = false;  /* impl !A for B: in Unit::refusals */
    bool is_reserved = false;  /* no type has it yet: in Unit::refusals */
    bool is_wrong = false;     /* its header: it conflicts with none */
    bool was_followed = false; /* Checker::check_endless() was here */
    bool is_unsaid = false;    /* ... which has not been reported yet */
    bool is_walked = false;    /* by dead-code.cpp */
    bool is_derived = false;   /* written for a #[derive(...)] */
    /* another is for the same type but for a `for<'a>`, which a Type does not
       say (Program::differ_in_binders) */
    bool has_binder_twin = false;
    bool is_constant = false;         /* `impl const A for B` */
    bool has_loose_lifetimes = false; /* E0207 */
    /* it names a type of a file of core that is not there yet */
    bool names_missing = false;
    /* the type and the trait's arguments, once converted, if there are no
       generics (TraitRef) */
    Type *type = nullptr;
    List<Type *> trait_arguments;
    /* what the type and the trait's arguments are, whatever the generics stand
       for: a type of the form, without its arguments' types (of a tuple `length`
       says how many).  Null: not known, or it depends on them */
    List<const Type *> forms;
    bool has_forms = false;
};

} // namespace rust
#endif
