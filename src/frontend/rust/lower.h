/*
 * lower.h: a checked crate lowered to VIR and data (codegen/gen.h,
 * object.h).
 *
 * CrateLowering keeps the functions still to be made: the crate's own, then
 * each instance something calls.  FunctionLowering makes one, from the
 * syntax tree the checker has just annotated for that instance.
 *
 * A value is lowered by its type's Form: a scalar is a VIR value; anything
 * larger, a reference to a slice or str (its address and length) included,
 * is the address of memory that holds it, which nobody else writes to; a
 * type without bytes is nothing.
 */
#ifndef VCC_FRONTEND_RUST_LOWER_H
#define VCC_FRONTEND_RUST_LOWER_H

#include "object.h"

namespace rust
{

using Binary = codegen::gen::Binary;
using Compare = codegen::gen::Compare;
using FunctionBuilder = codegen::gen::FunctionBuilder;
using Label = codegen::gen::Label;
using Passing = codegen::gen::Passing;
using Scalar = codegen::gen::Scalar;
using Signature = codegen::gen::Signature;
using Value = codegen::gen::Value;

enum class Form : uint8_t { Nothing, Scalar, Memory };

/* the scalar a type of Form::Scalar is */

/* the Rust v0 symbol name of an instance, and of a static
   (mangle.cpp) */
void mangle_function(Program &program, Type *definition, OwnedArray<char> &out);
/* other objects may use the function by its name */
bool is_exported(const Program &program, const Type &definition);
/* the object is for programs that use the crate, one of the library's or ours */
bool is_for_others(const Unit &unit, const Module &of);
/* the place is not a variable's */
bool is_temporary(const Owned &place);
/* what core's type_id knows a type by */
uint64_t type_number(Program &program, Type *t);
void mangle_closure(Program &program, const ClosureType &c,
                    OwnedArray<char> &out);
void mangle_static(Program &program, const Constant &c, OwnedArray<char> &out);

/* f is declared as an intrinsic of LLVM's (lower-llvm.cpp) */
bool is_llvm_function(const Unit &unit, const Function &f);

/* the number that these bytes are, the low ones first */
Bits number_of(const uint8_t *bytes, size_t size);

/* rather than once, with the crate that it is in */
bool is_made_where_used(const Type &definition);

class CrateLowering final : public codegen::gen::LaneTables
{
  public:
    CrateLowering(Program &of, ObjectUnit &to, const LibraryObject &with)
        : program(of), object(to), library(with), checker(of)
    {
        program.lowering = this;
    }
    /* false: errors were reported */
    bool run();

    Form form_of(Type *t);
    /* a closure's function, which is made with the one it is in.  It is told
       where the call is, if it asks (Program::is_tracked_closure) */
    Symbol closure_symbol(Type *closure);
    /* ... for a pointer to a function, whose call tells nothing */
    Symbol pointed_closure_symbol(Type *closure);
    Type *pointed_constructor(Type *closure);
    /* the symbol of an instance, which is made if it is not yet */
    Symbol function_symbol(Type *definition);
    /* ... that a call by its name calls: with where that is, if the function
       asks (Program::is_tracked) */
    Symbol called_symbol(Type *definition);
    /* the memory of core's Location for a place of the program */
    Symbol location_symbol(Location at);
    Type *with_checks(Type *definition) const;
    static uint32_t checks_in(const Type *of);
    /* what the function that is being lowered checks (Unit::checks) */
    uint32_t checks = 0;
    /* of the C library */
    Symbol c_function(const char *name);
    Symbol static_symbol(Constant &c);
    void place(Symbol s, const Placement &placement);
    Symbol dispatching_symbol(Type *definition);
    /* a promoted constant's memory (reference.destructors.scope.const-
       promotion), or 0: e is none.  is_run: any value is, by running it */
    Symbol promoted(Expression &e, Type *t, bool is_run = false,
                    bool is_changed = false);
    /* what a value may have in it that keeps it from being a constant's data */
    enum class Part : uint8_t {
        Destructor, /* that would run */
        Cell,       /* an UnsafeCell, which a shared reference may change */
    };
    bool type_has(Type *t, Part part);
    bool type_is(Type *t, Part part);
    bool data_has(Type *t, uint64_t at, const cc::RawData &data, Part part);
    bool value_has(Expression &e, Part part);
    bool is_shareable(Expression &e);
    Symbol block_symbol(Expression &e);
    bool base_has(Expression &e, Part part);
    bool known_data(Expression &e, cc::RawData &data, uint64_t &at);
    Symbol symbol_named(Expression &e);
    /* a constant's data into those at `at` */
    bool copy_constant(Symbol constant, StaticData &out, uint64_t at);
    uint32_t variant_in(Type *t, uint64_t at, const cc::RawData &data);
    /* the pattern that matches the t at `at` of a constant's data; null: a part
       of it is what no pattern is */
    Pattern *pattern_in(Type *t, uint64_t at, const cc::RawData &data,
                        Location where);
    bool is_structural(Type *t);
    void not_structural(Type *t, Location where);
    Pattern *elements_in(Type *t, uint64_t count, uint64_t at,
                         const cc::RawData &data, Location where);
    /* what the reference at `at` of data leads to: `count` elements of a slice
       or bytes of a str, from `start` on */
    struct Referred {
        cc::RawData data{};
        uint64_t start = 0, count = 0;
    };
    bool lead(Type *to, uint64_t at, const cc::RawData &data, Referred &out);
    /* the t at `at` of data as a type's constant; null: it cannot be one */
    Type *part_in(Type *t, uint64_t at, const cc::RawData &data);
    Pattern *referred_in(Type *t, uint64_t at, const cc::RawData &data,
                         Location where);
    bool is_promotable(Expression &e);
    /* e names memory */
    static bool is_place(const Expression &e);
    /* the functions of `of` that the object's type calls, behind its
       destructor, size and alignment (objects.cpp) */
    Symbol table_symbol(Type *of, Type *as);
    /* a number for the body that is lowered next */
    uint32_t next_body()
    {
        return ++lowered_count;
    }
    size_t table_count() const
    {
        return tables.size();
    }
    /* those made later: they have the size of a type that was assumed */
    void forget_tables(size_t from)
    {
        tables.resize(from);
    }
    /* the function of a call through the Fn traits (objects.cpp) */
    Symbol callable_symbol(Type *definition, bool is_tracked = false);
    /* the function that drops a t at its parameter */
    Symbol drop_symbol(Type *of);
    void refuse_destructor(Type *t, Location at);
    /* the type that the function of that symbol drops, or null */
    Type *dropped_by(Symbol symbol) const;
    void has_other_in_constant(Type *f, Type *in_constant);
    /* the number of a place, for VIR's instructions */
    uint32_t noted_place(Location at);
    /* the function that a run has something else for, by its symbol */
    const Function *own_of_constants(Symbol symbol) const;
    Symbol symbol_in_constant(Symbol symbol);
    /* the words are a private constant's (lower-lane-registers.cpp) */
    uint32_t constant_words(const uint32_t *words, uint32_t count) override;
    /* where a constant's value is, a run's result */
    Symbol constant_symbol(Constant &c);
    OwnedArray<Type *> drops;           /* by their symbols */
    OwnedArray<uint32_t> refused_drops; /* where they are */
    Symbol evaluated(Expression &e, Type *t);
    Symbol associated_symbol(Type *own, Type *t);
    Bits number_in(Symbol constant) const;
    /* a constant checked, for its value to be lowered */
    bool ready(Constant &c);
    /* before c's value is lowered in the place of its name; false: it already
       is, which is reported */
    bool open(Constant &c);

    /* how t is passed or returned; its form is Memory */
    Passing passing_of(Type *t, bool is_result);
    bool is_vector(Type *t);
    bool is_wide_vector(Type *t);
    bool has_half(Type *t);
    void require_narrow(Location at, const SignatureTypes &types);
    bool has_good_immediate(const Type &definition) const;
    void refuse_immediate(Location at);
    void add_parameter(Signature &signature, Type *t, bool is_unnamed);
    void add_result(Signature &signature, Type *t);

    /* ---- run at compile time (evaluate.cpp) ---- */
    /* the value of e, checked, of type t, or what `called` returns, into
       out's zeros */
    Evaluation run(Expression *e, Type *called, Type *t, StaticData &out,
                   uint64_t at);
    Evaluation run_scalar(Expression *e, Type *called, Type *t, Bits &bits);
    void evaluate(Constant &c);
    bool keep(const vir::RunMemory &memory, Type *t, uint64_t at,
              StaticData &out, uint32_t depth);
    /* between two items */
    void forget_open();
    bool finish_run(const vir::RunMemory &memory, Type *t, uint64_t at,
                    StaticData &out, bool &has_lost);
    bool is_open(Symbol symbol) const;
    uint64_t size_of_data(Symbol symbol);
    /* a function that waits to be made, if symbol is one's */
    void make_now(Symbol symbol);

    Program &program;
    ObjectUnit &object;
    const LibraryObject &library;
    /* what every panic calls, core's or std's */
    std::array<Symbol, 2> panic_symbols{};
    Symbol personality();

    /* lower-assembly.cpp */
    void assembly_text(const Assembly &of, const Expression &given,
                       const uint32_t *registers, uint32_t first_label,
                       OwnedArray<char> &out);

  private:
    void assembly_constant(Expression &e, OwnedArray<char> &out);
    void append_name(Symbol symbol, OwnedArray<char> &out);
    void assembly_symbol(const Expression &e, OwnedArray<char> &out);
    void write_assembly(const Type &definition);
    /* of the function with definition's own body */
    static Symbol body_symbol(const Type &definition);
    void ask_for(Type *definition);
    bool is_only_declared(const Type &definition,
                          const OwnedArray<char> &name) const;
    void make_library();
    void note_asker(Type *definition);
    void name_function(Type *definition, OwnedArray<char> &out);
    void scalar_fields(Type *t, uint64_t at,
                       OwnedArray<codegen::gen::Field> &out);
    /* a whole block of a run's heap as data, `place` that of its start */
    Symbol keep_block(const vir::RunMemory &memory, uint64_t address,
                      const vir::RunPlace &place, uint32_t depth);
    bool keep_address(const vir::RunMemory &memory, const Type &t, uint64_t at,
                      StaticData &out, uint32_t depth);
    void run_associated(Type *own, Type *t, StaticData &out);
    Evaluation run_checked(Type *own, Type *t, StaticData &out);
    bool evaluate_used(const Checker &by);
    Symbol constant_data(const StaticData &data, uint32_t align,
                         bool is_changed = false);
    Symbol numbered_data(const StaticData &data, uint32_t align,
                         bool is_changed);
    void report_cycle(const Constant &c);
    static void write_address(StaticData &out, uint64_t at, Symbol symbol);
    Symbol private_function(const char *format);
    void make_drop(Type *of);
    bool write_evaluated(Expression &value, Type *t, uint64_t at,
                         StaticData &out);
    bool write_constant(Expression &e, Type *t, uint64_t at, StaticData &out);
    bool write_static(Expression &e, Type *t, uint64_t at, StaticData &out);
    bool write_adjusted(Expression &e, Type *t, uint64_t at, StaticData &out);
    bool write_static_value(Expression &e, Type *t, uint64_t at,
                            StaticData &out);
    bool write_fields(Expression &e, Type *t, uint64_t at, StaticData &out);
    static void write_bytes(StaticData &out, uint64_t at, Bits bits,
                            uint64_t size);
    void write_tag(StaticData &out, uint64_t at, Type *t, const Variant &v);
    void lower_main();
    void find_tests(OwnedArray<Function *> &out);
    void name_test(const Function &f, OwnedArray<char> &out) const;
    void list_tests(FunctionBuilder &b, const OwnedArray<Function *> &tests,
                    Value count, Value texts);
    void list_test(FunctionBuilder &b, Function &f);
    void allow_features(Symbol function, Features features);
    /* an instance, checked with `with`, and its closures */
    void make(Type *definition, Checker &with);
    void make_later(Function &f);
    [[nodiscard]] bool check_unused();
    void check_symbols();
    void evaluate_constants();
    bool has_constants(const Checker &with);
    /* no type or impl is wrong: bodies are not only checked */
    bool is_sound = true;
    void check_unused(Function &f);
    void check_unused(const Constant &c, bool is_generic);
    Type *next_pending();
    void make_closures(Checker &with);
    void make_closure(Type *closure);

  public:
    Symbol once_symbol(Type *closure);
    /* the coroutine's body, and with it how much it keeps */
    void make_coroutine(Type *coroutine, vir::CoroutineFrame &frame);

  private:
    /* an instance's function, a closure's, one of the Fn traits' for what has
       no impl (callable_symbol), one that drops a value, or one that calls
       an instance that is told where from (function_symbol) */
    enum class Role : uint8_t {
        Function,
        Closure,
        Once, /* the async closure's, if the call takes it */
        Callable,
        Drop,
        Untracked,
        Pointed,   /* pointed_closure_symbol's */
        Coroutine, /* a coroutine's body (lower-coroutines.cpp) */
        Resuming   /* the trait's function that runs it */
    };
    void verify_unsplit(vir::Function &built, Location at);
    void lower_body(Type *of, Symbol symbol, Role role,
                    const SignatureTypes &types, Location at,
                    vir::CoroutineFrame *frame = nullptr);

    Checker checker;
    OwnedArray<Type *> pending;
    /* of constants: their trees keep what was found */
    OwnedArray<Type *> pending_closures;
    OwnedArray<Type *> pending_drops;
    /* by a function's symbol: what a run has in its place, or null */
    OwnedArray<Type *> others_in_constant;
    OwnedArray<Constant *> statics; /* by symbol */
    void has_symbol(Constant &a_static, Symbol symbol);
    /* by symbol: of Function::has_other_in_constant */
    OwnedArray<Type *> own_in_constant;
    /* by symbol: the library's object has it, or null */
    OwnedArray<Type *> in_library;
    void find_in_library(Type *definition, Symbol symbol);
    const Type *instance = nullptr; /* the one being made */
    bool is_too_deep = false;       /* the limit of it was reported */
    struct Table {
        const Type *of = nullptr;
        const Type *object = nullptr;
        Symbol symbol = 0;
    };
    OwnedArray<Table> tables;
    struct Written {
        uint32_t at = 0;
        Symbol symbol = 0;
    };
    OwnedArray<Written> locations;             /* in the order of `at` */
    OwnedArray<const Constant *> open_statics; /* being written */
    /* what a run's references are to, once it is data */
    struct Kept {
        uint64_t address = 0;
        const Type *type = nullptr;
        uint64_t size = 0;
        Symbol symbol = 0;
    };
    OwnedArray<Kept> interned;
    /* the blocks of a run's heap that are data, by their number */
    OwnedArray<Symbol> kept_blocks;
    /* CrateLowering::noted_place's, from 1 on */
    OwnedArray<Location> noted_places;
    bool is_block_lost = false; /* freed, or not made global */
    Symbol personality_symbol = 0;
    uint32_t run_depth = 0; /* of constants that use others */
    uint32_t promoted_count = 0, private_count = 0;
    /* of the constants that nothing changes, by what they are made of */
    OwnedMap<common::StringKey, Symbol> constants_by_data;
    uint32_t lowered_count = 0;
};

void resize_to_zeros(StaticData &data, uint64_t size);
List<Type *> with_location(Program &program, List<Type *> parameters);

/* a place that owns a value with a destructor: a variable, a temporary, or a
   part of one that something moves out of (lower-drops.cpp) */
struct Owned {
    enum class Kind : uint8_t { Whole, Field, Content /* a Box's */ };
    Kind kind = Kind::Whole;
    Type *type = nullptr;
    /* a Whole's */
    Local *local = nullptr;
    /* ... or a temporary's: what it is the value of, if it is reached there */
    const Expression *temporary = nullptr;
    Location at; /* where it is made */
    Value address;
    /* a Field's: an array's have no variant */
    uint32_t variant = 0, index = 0;
    const Owned *parent = nullptr;
    Owned *first = nullptr, *next = nullptr; /* its parts */
    /* something moves out of it: then flag is where it says whether its value
       is there */
    bool is_moved = false;
    Value flag;
    /* an array's: where the number of elements is that are gone */
    Value gone;
};

/* null: nothing moves out of that part alone */
Owned *find_part(const Owned &whole, Owned::Kind kind, uint32_t variant,
                 uint32_t index);

/* What code leaves scopes by.  In rustc all ways out of the same kind to the same
   place share the code that drops what they leave, and with it what may have
   been moved */
enum class Leaves : uint8_t {
    End /* alone */,
    Return,
    Unwind,
    Coroutine,
    Jump
};

/* a flag of an Owned's that is set or cleared, in a block of the function's */
struct FlagChange {
    uint32_t block = 0, flag = 0;
    bool is_there = false;
};

/* the drop of a place that has parts with flags, at the end of a block: `count`
   of FunctionLowering::flags_asked, from `first` on, are its own */
struct PartialDrop {
    uint32_t block = 0, branch = 0;
    uint32_t first = 0, count = 0;
    Leaves by = Leaves::End;
    uint32_t to = 0; /* a Jump's label */
    /* the first flag is the same: whether both are of one place, not of one and
       a part of it, on ways out of the same kind to the same place */
    bool shares(const PartialDrop &other) const
    {
        return by != Leaves::End && by == other.by && to == other.to &&
               count == other.count;
    }
};

/* the rest of a destructor or an assignment, if a part of it panics
   (lower-unwind.cpp) */
struct Rest {
    enum class Kind : uint8_t {
        Parts,    /* the type's own destructor runs: its parts' are left */
        Part,     /* a part, `part`, of the type */
        Elements, /* those from the number at counter to end */
        Box,      /* its memory */
        Assigned, /* what is at `from` was to go to address */
    };
    Kind kind = Kind::Parts;
    Type *type = nullptr;
    Value address;
    Type *part = nullptr;
    uint32_t variant = 0, index = 0;
    Owned *place = nullptr;
    Value counter, end;
    Value from;
    /* the way out that the drop it is the rest of is on */
    Leaves by = Leaves::End;
    Label to;
};

struct Scheduled {
    Owned *value = nullptr; /* null: it has another owner now */
    const Rest *rest = nullptr;
    bool is_operand = false;
    bool is_extended = false;
    bool is_gone = false; /* the code being made has dropped it */
    /* a `super let`'s: how many of the blocks around it it outlives */
    uint32_t outlives = 0;
    uint32_t scope = 0; /* the later one begins inside the others */
    /* where a call that panics lands, if this is the last value there is, and
       what then drops it; that is its pads' number `pad`, right as long as the
       next one and what is known of the value are */
    Label lands, cleans;
    uint32_t next = 0, shape = 0;
    size_t pad = 0;
};

/* what is made at the function's end for one that was scheduled */
struct Pad {
    Label lands, cleans;
    Owned *value = nullptr;
    const Rest *rest = nullptr;
    uint32_t next = 0; /* the label behind it; 0: the panic goes on */
};

/* memory: where it is, how many elements a slice or str there has, and, of a
   temporary, its destructor */
struct Reached {
    Value address;
    Value length;
    Owned *owned = nullptr;
    /* the place, if the closure has taken parts of it and not all: each is
       matched where it is */
    const Expression *parted = nullptr;
};

/* a part of a place that a closure has, and what is matched against it */
struct HeldPart {
    Pattern *pattern = nullptr;
    Type *type = nullptr;
    Local *held = nullptr;
};

/* how large a value is, and its alignment */
struct Extent {
    Value size, align;
};

struct LoopTarget {
    const Expression *loop = nullptr;
    Label next, end;
    /* where a loop's value goes, if it has one */
    Type *type = nullptr;
    Value result;
    LoopTarget *outer = nullptr;
    size_t scheduled = 0; /* what was, outside it */
    size_t slots = 0;     /* ... and the slots there were */
    uint32_t scope = 0;   /* the one around it */
};

class FunctionLowering
{
    friend class AssemblyLowering;

  public:
    FunctionLowering(CrateLowering &of, Type *definition,
                     FunctionBuilder &builder)
        : crate(of), program(of.program), unit(of.program.unit),
          types(of.program.types), instance(definition), self(of.next_body()),
          b(builder), checks(unit.checks[of.checks]),
          checks_overflow(may_overflow(definition) ||
                          is_of_constant(definition))
    {
        unwinds = unit.unwinds;
    }
    /* whether arithmetic that overflows is to panic in it: the library's own
       is as it is without checks */
    bool may_overflow(const Type *definition) const
    {
        const Function *f = nullptr;
        if (definition && definition->is(Type::Kind::Definition))
            f = definition->function;
        if (!checks.overflow || !f || f->inherits_overflow)
            return checks.overflow;
        if (f->module->in_core && unit.has_newer_library)
            return false;
        return unit.checks_of(*f->module).overflow;
    }
    /* whether it checks the raw pointers it dereferences, and the enums it
       transmutes something to, as rustc does with -Zub-checks: the library's
       own functions do not */
    bool may_misuse(const Type *definition) const
    {
        const Function *f = nullptr;
        if (definition && definition->is(Type::Kind::Definition))
            f = definition->function;
        return checks.misuse && unit.has_newer_library && unit.standard &&
               (!f || !f->module->in_core) && !is_of_constant(definition);
    }
    /* what a place is reached for */
    enum class Reason : uint8_t { Name, Use, Borrow };
    Reason reason = Reason::Name;
    Type *borrowed = nullptr; /* the type of the place that is */
    void check_pointer(Type *t, Value address);
    void check_enum(Type *t, Value address);
    void run(const SignatureTypes &signature);
    void run_closure(const SignatureTypes &signature);
    void run_coroutine();
    bool makes_once = false;
    void run_once(const SignatureTypes &signature);
    void run_resuming(Type *definition, const SignatureTypes &signature);
    static void coroutine_signature(Signature &signature);
    /* calls the value of type `of` at its first parameter with the elements
       of the tuple that is the second */
    void run_callable(Type *definition, const SignatureTypes &signature);
    void run_drop(Type *of);
    /* the code for a call that panics, behind the function's own */
    void finish_unwinding();
    /* once all of the function is made: which of the places that drop_partly()
       met are whole */
    void settle_drops();
    /* calls definition from where it is */
    void run_pointed(Type *closure, const SignatureTypes &signature);
    void run_untracked(Type *definition, const SignatureTypes &signature);
    /* writes e's value, or what `called` returns, to its parameter */
    void refuse_drop(Type *t, Location at);
    void run_constant(Expression *e, Type *called, Type *t, bool may_fail);

  private:
    /* (a constant's value overflows at every level) */
    static bool is_of_constant(const Type *definition)
    {
        while (definition && definition->is(Type::Kind::Closure))
            definition = definition->closure->in;
        return !definition || !definition->function ||
               definition->function->constant;
    }
    /* where the code being made is, for a panic: a Location */
    Value location();
    /* where core calls what is behind a reference that is called itself */
    Location referring();
    /* the place of the expression being made; the function's own caller's */
    Location current;
    Value caller;
    /* the parameters' values, each in memory of its own */
    void receive(const SignatureTypes &signature, OwnedArray<Value> &out);

    /* ---- values in memory (lower.cpp) ---- */
    Form form_of(Type *t)
    {
        return crate.form_of(t);
    }
    static Value zero_of(Scalar s, FunctionBuilder &b);
    Value slot_of(Type *t);
    /* a call that is asm! */
    Value evaluate_assembly(const Expression &e, Value into);
    /* t's value at address: loaded, or the address itself */
    Value load(Type *t, Value address);
    void store(Type *t, Value address, Value v);
    Value load_scalar(Scalar s, Value address);
    void store_scalar(Scalar s, Value address, Value v);
    /* the address of memory with t's value v in it */
    Value spill(Type *t, Value v);
    /* a value of t where control does not come */
    Value anything(Type *t, Value into);
    Value size_constant(uint64_t n);
    /* a reference to a slice or str: its two words */
    Value make_fat(Value address, Value length, Value into);
    Reached open_fat(Value fat);
    Value text(const char *s);
    Value text(List<uint8_t> s);
    Value reference_to(const Reached &at, Value into);

    /* ---- expressions (lower-expressions.cpp) ---- */
    /* e's value, its coercion done.  into: where a value of Form::Memory
       is to be made; it is returned then */
    Value evaluate(Expression *e, Value into = {});
    Value evaluate_adjusted(Expression *e, Value into);
    Value evaluate_kind(Expression *e, Value into);
    Reached reach(Expression *e);
    Reached reach_place(Expression *e);
    Value static_address(Constant &c);
    /* what e, a reference or a place, leads to through `peeled` references;
       t: the type there */
    Reached reach_through(Expression *e, uint32_t peeled, Type *&t);
    Symbol shared_symbol(Expression *e);
    Reached reach_shared(Expression *e, uint32_t peeled, Type *&t);
    Value borrow(Expression *e, bool is_mutable, Value into);
    Value borrow_raw(Expression *e, bool is_mutable, Value into);
    Value evaluate_path(Expression *e, Value into);
    Value moved(Expression *e, Value into);
    Type *box_behind(const Expression &e);
    Value box_pointer(Type *box, Value address);
    Value evaluate_box(Expression *e, Value into);
    Value evaluate_constant(Constant &c, Type *t, Value into);
    Value constant_at(Symbol constant, Type *t, Value into);
    Value evaluate_associated(Expression *e, Value into);
    Value evaluate_number(const Expression *e);
    Value evaluate_parts(Expression *e, Value into);
    Value evaluate_struct(Expression *e, Value into);
    Value evaluate_repeat(Expression *e, Value into);
    Value evaluate_range(Expression *e, Value into);
    Value evaluate_assign(Expression *e);
    Value evaluate_compound(Expression *e);
    Value evaluate_binary(Expression *e, Value into);
    Value evaluate_unary(Expression *e, Value into);
    Value evaluate_cast(Expression *e);
    void set_tag(Type *t, const Variant &v, Value address);
    Reached reach_index(Expression *e);

    /* ---- arithmetic (lower-arithmetic.cpp) ---- */
    /* of whole words, wrapping, as unsigned ones */
    Value combine(Binary op, Value x, Value y)
    {
        return b.binary(op, x, y, false, false);
    }
    /* an integer, a bool or a character */
    Value number(Type *t, Bits bits);
    Value compare_numbers(Compare how, Type *t, Value x, Value y);
    Value arithmetic(Operator op, Type *t, Value x, Value y, Type *amount);
    Value integer_arithmetic(Binary op, Type *t, Value x, Value y,
                             Value *overflows);
    Value divide(Operator op, Type *t, Value x, Value y);
    Value shift(Operator op, Type *t, Value x, Value y, Type *amount);
    Value single_of_half(Value v);
    Value half_of_float(Value v, Scalar s);
    Value quad_arithmetic(Binary op, Value x, Value y);
    Value quad_compare(Compare how, Value x, Value y);
    Value quad_convert(Value v, Type *from, Type *to);
    Value quad_with_sign(Binary op, Value v);
    Value negate_float(const Type *t, Value v);
    Value square_root(const Type *t, Value v);
    Value call_c_with_halves(Type *definition, const Value *arguments);
    Value convert_number(Value v, Type *from, Type *to);
    Value float_to_integer(Value v, Type *from, Type *to);
    /* `as` between numbers */
    Value cast_number(Value v, Type *from, Type *to);
    /* is_negated: != */
    Value tuples_differ(Type *t, Value x, Value y);
    Value compare_wide(Compare how, Value x, Value y);
    Value equals(Type *t, Value x, Value y, bool is_negated = false);
    Value compares(Operator op, Type *t, Value x, Value y);
    void panic_if(Value condition, const char *message);
    void panic_about(const char *before, Type *t, const char *after);
    bool require_inhabited(Type *t);
    void panic_unless(Value condition, const char *function,
                      const Value *arguments);

    /* ---- 128-bit integers, by address (lower-wide.cpp) ---- */
    Value wide_word(Value x, uint32_t i);
    Value make_wide(FunctionBuilder::Words words);
    FunctionBuilder::Words open_wide(Value x);
    Value wide_arithmetic(Binary op, Type *t, Value x, Value y,
                          Value *overflows);
    Value wide_multiply(Type *t, Value x, Value y, Value *overflows);
    Value wide_magnitude(Value v, Value sign);
    Value have_signs(Value left, Value right);
    Value wide_divide(Binary op, Type *t, Value x, Value y);
    Value wide_compare(Compare how, Type *t, Value x, Value y);
    /* a call of a function of the compiler's run-time library */
    Value call_runtime(codegen::gen::Runtime helper, List<Type *> parameters,
                       Type *returned, const Value *arguments);
    /* where one of the two types is wide */
    Value wide_convert(Value v, Type *from, Type *to);
    Value count_bits(Intrinsic what, Type *t, Value x);
    Value wide_number(Bits bits);
    Value wide_discriminant(Type *t, Value address);
    Value ordered_discriminant(Type *t, Value address);

    /* ---- vectors, by address (lower-vectors.cpp) ---- */
    struct Lanes {
        Type *element = nullptr;
        uint64_t count = 0, size = 0; /* one's */
        Value address;
    };
    Lanes lanes_of(Type *t, Value v);
    Value lane_address(const Lanes &of, uint64_t at);
    Value lane(const Lanes &of, uint64_t at);
    Value lane_at(const Lanes &of, Value index);
    Value is_set(const Lanes &mask, uint64_t at);
    Value bit_of(Value bytes, uint64_t at);
    void choose(Type *t, Value condition, Value yes, Value no, Value into);
    Value lane_binary(codegen::gen::Binary op, Type *t, Value x, Value y);
    Value lane_funnel(bool is_left, Type *t, const Value *of);
    Value lane_library(const char *name, Type *t, const Value *of,
                       uint32_t count);
    Value lane_each(Intrinsic does, Type *t, const Value *of);
    Value lane_result(const LaneIntrinsic &row, Type *t, Type *made,
                      const Value *of, uint32_t count);
    Value reduce(const LaneIntrinsic &row, const Lanes &of, const Value *begin);
    void store_where(const Lanes &of, Value condition, uint64_t at,
                     Value address);
    void lane_memory(const LaneIntrinsic &row, Type *definition,
                     const Value *arguments, const Lanes &to);
    /* the call that is being made, for what is wrong with an intrinsic's */
    Location calling;
    bool refuse_intrinsic(const char *why);
    bool lanes_fit(const LaneIntrinsic &row, const SignatureTypes &signature);
    bool memory_fits(const LaneIntrinsic &row, const SignatureTypes &signature);
    bool shuffle_fits(const Lanes &x, const SignatureTypes &signature);
    bool reduction_fits(const LaneIntrinsic &row, const Lanes &x,
                        const Type *made);
    bool atomic_fits(const Type &t);
    Value lanes_intrinsic(Type *definition, const Value *arguments, Value into);
    /* ... in whole registers (lower-lane-registers.cpp) */
    const Expression *call_made = nullptr; /* the call that is being made */
    VectorRegisters vector_registers();
    /* LLVM's own functions (lower-llvm.cpp) */
    InstructionType instruction_type(Type *t);
    Value one_instruction(const codegen::X86Operator &op,
                          const SignatureTypes &signature,
                          const Value *arguments, Value into);
    Value by_stencil(const X86Stencil &stencil, const SignatureTypes &signature,
                     const Value *arguments, Value into);
    Type *written_llvm(Function &written, const SignatureTypes &signature,
                       const Value *arguments);
    Value known_instruction(std::string_view name,
                            const SignatureTypes &signature,
                            const Value *arguments, Value into);
    Value call_llvm(Type *definition, const Value *arguments, Value into);
    codegen::gen::X64LaneOperations lane_registers();
    bool select_in_registers(const SignatureTypes &signature,
                             const Value *arguments, Value into);
    bool shuffle_numbers(const SignatureTypes &signature,
                         OwnedArray<uint32_t> &out);
    bool shuffle_in_registers(const SignatureTypes &signature,
                              const OwnedArray<uint32_t> &numbers,
                              const Value *arguments, Value into);
    bool numbers_fit(const LaneIntrinsic &row, const SignatureTypes &signature,
                     const Value *arguments);
    Value bits_in_registers(const Lanes &mask, Type *made);
    void done_in_registers();
    bool works_in_registers(const LaneIntrinsic &row,
                            const SignatureTypes &signature,
                            const Value *arguments, Value into);
    bool lanes_in_registers(const LaneIntrinsic &row,
                            const SignatureTypes &signature,
                            const Value *arguments, Value into);

    /* ---- control flow (lower-control.cpp) ---- */
    Value evaluate_block(const Block *block, Value into);
    void lower_let(const Statement &s, bool is_extended);
    void condition(Expression *e, Label yes, Label no);
    Value evaluate_if(Expression *e, Value into);
    Value evaluate_match(Expression *e, Value into);
    Value evaluate_loop(Expression *e, Value into);
    void lower_for(Expression *e);
    void lower_for_range(Expression *e);
    void lower_for_elements(Expression *e);
    void lower_for_iterator(Expression *e);
    Value evaluate_jump(Expression *e);
    Value evaluate_try(Expression *e, Value into);
    void return_value(Value v);
    void open_loop(LoopTarget &target, const Expression *e);
    void lower_body(LoopTarget &target, const Expression *e);

    /* ---- coroutines (lower-coroutines.cpp) ---- */
    /* what a coroutine's body is called with */
    struct Resumption {
        Value frame, given, out;
        Value how; /* a How */
        /* what it writes to `out` */
        Type *type = nullptr;
    };
    Resumption resumption;
    /* for what a coroutine is run: until it stops; to be dropped; to be dropped
       by one that waits for that, which is told at `out`, a byte, that it is not
       done yet */
    enum class How : uint8_t { Runs, Drops, DropsAwaiting };
    /* it waits for the destructors of what it drops from here on */
    bool awaits_drops = false;
    /* the code is on the way of How::DropsAwaiting */
    bool is_ending = false;
    /* what it has made and still uses: when it is done with one it says so.
       Of a function that is no coroutine: the large ones */
    OwnedArray<Value> slots;
    /* a large slot, which has one value after the other */
    struct Room {
        Value address;
        uint64_t size = 0;
        uint32_t align = 1;
        uint32_t turn = 0; /* how many values were in it before */
        bool is_free = false;
    };
    OwnedArray<Room> rooms;
    /* more than 0 where code is made again whose variables have their slots */
    uint32_t keeps_rooms = 0;
    static bool is_large(uint64_t size)
    {
        /* (less is taken apart by the optimizer, a slot at a time) */
        constexpr uint64_t small = 64;
        return size > small;
    }
    void free_room(Value address);
    void check_room(const Local &local) const;
    /* the argument that may stay where it is while it is passed */
    const Expression *passed = nullptr;
    bool call_copies() const;
    bool may_stay(const Expression &call, const List<Expression *> &items,
                  uint32_t at);
    /* what p, a parameter, names is where it was passed */
    void keep_parameter(Pattern *p, Type *t, Value address);
    Value make_slot(uint64_t size, uint32_t align);
    void release_slots(size_t first);
    void release_branch(const Expression &e, size_t since);
    /* the same on a way out: they are still there on the others */
    void end_slots(size_t first);
    /* those made since then that a call of definition took as its arguments,
       which gave `given`: it has moved out of them */
    void release_arguments(size_t since, Type *definition,
                           const OwnedArray<Value> &arguments, Value given);
    void set_state(uint32_t state);
    void suspend();
    Value is_dropping();
    Type *resumed_type(Type *coroutine);
    void write_variant(Type *t, uint32_t variant, Type *payload, Value v,
                       Value at);
    void write_yielded(Type *payload, Value v);
    void write_pending();
    void write_end(Value v);
    void finish_coroutine(Value v);
    void hold_captures(Value from);
    Value evaluate_await(Expression *e, Value into);
    Value evaluate_yield(Expression *e, Value into);
    void drop_coroutine(Type *t, Value address);
    void run_dropped(Type *t, Value address, How how, Value out);
    Value is_run_for(How how);
    void drop_all();
    Value wait_for(Type *polls, Value future);
    void drop_awaiting(Type *t, Value address);
    void drop_in_place();
    void wait_for_drop(Type *future, Value at);

    /* ---- patterns (lower-patterns.cpp) ---- */
    /* binds p's variables to what is at address, of type t, or goes to no */
    void match_slice(Pattern *p, Type *t, Value address, Label no);
    void match_pattern(Pattern *p, Type *t, Value address, Label no);
    /* ... which matches everything */
    /* where a match's arms go when they are done */
    struct MatchEnd {
        Type *type = nullptr;
        Value into;
        Label end;
        size_t first = 0; /* of what is scheduled */
    };
    void lower_arm(const Arm &arm, const MatchEnd &at);
    void match_guarded(const Arm &arm, Type *matched, const Reached &value,
                       Label no, const MatchEnd &at);
    void match_all(Pattern *p, Type *t, Value address);
    /* a pattern's `address`: where e is; of an unsized type, where a reference
       to it is */
    Reached matched_at(Expression *e);
    /* p against what is at the place, and what its variables take of there */
    void match_at(Pattern *p, Type *t, const Reached &at, Label no);
    void take_at(Pattern *p, Type *t, const Reached &at);
    void bind(Pattern *p, Type *t, Value address);
    Value local_slot(Local *local);
    /* ---- what a closure has captured ---- */

    /* what the closure has of the place that is `steps` from local, and with
       how many of them; null: nothing */
    const Capture *capture_of(const Local *local, const PlaceStep *steps,
                              size_t count, uint32_t &used) const;
    /* ... if it is e, dereferenced `peeled` times */
    Local *held_place(const Expression &e, uint32_t peeled);
    static Reached held_at(const Local &held)
    {
        return {.address = held.slot, .length = held.length};
    }
    /* e's value, if what it refers to is captured */
    Value held_reference(const Expression &e, uint32_t peeled);
    Reached reach_captured(const Capture &c);
    /* where e is, a place of which the closure has only parts; none: it has it
       all, or nothing of it */
    Value captured_whole(const Expression &e);
    /* where the closure has this field of a struct's base, if it has not all of
       the base; null: it has */
    Local *held_field(const Expression &base, uint32_t field);
    /* the closure has only parts of e, a place, and has taken one of them */
    bool is_parted(const Expression &e);
    void find_parts(const Expression &e, Pattern *p, OwnedArray<HeldPart> &out);
    void find_parts(const Local *local, OwnedArray<PlaceStep> &steps,
                    Pattern *p, Type *t, OwnedArray<HeldPart> &out);
    Owned *owned_capture(const Capture &c, bool make);
    /* in a closure's body: what it has */
    const List<Capture> *captured = nullptr;
    void test(Value condition, Label no);
    /* the variant of the enum at address */
    Value discriminant(Type *t, Value address);
    Value load_tag(Type *t, Value address);

    /* ---- values with destructors (lower-drops.cpp) ---- */
    Owned *make_part(Owned &whole, Owned::Kind kind, uint32_t variant,
                     uint32_t index);
    Owned *owned_local(Local *local, bool make);
    Owned *owned_place(const Expression *e, bool make = false);
    Value address_of(const Owned &place);
    int64_t offset_in(Type *t, uint32_t variant, uint32_t index);
    void plan_moves(Expression *e, const Block *block);
    void plan_move(Owned *place, Location at);
    void plan_pattern(Owned *place, const Pattern *p);
    /* p is all that a temporary is matched against */
    void plan_value(const Expression &e, Owned *place, const Pattern *p);
    uint32_t elements_of(const Type &t, const Pattern &p,
                         const FieldPattern &f);
    bool moves(const Pattern *p);
    static bool is_given(const Expression &e, uint32_t field);
    bool can_move(const Expression &e) const;
    uint32_t packed_around(const Expression &e);
    uint32_t packed_around(const Owned &place);
    Value aligned(Type *t, Value address, uint32_t packed);
    void require_aligned(const Expression &e);
    void require_aligned(const Expression &matched, const Pattern &p);
    void require_aligned(const Pattern &p, Type *t, uint32_t packed);
    Value aligned_field(Type *whole, const FieldLayout &field, Value address);
    Value borrowed_field(Type *whole, List<FieldLayout> fields, uint32_t i,
                         Value of);
    uint32_t alignment(uint32_t natural) const;
    void refuse_move(Location at);
    void moved_from(const Owned *place);
    void move_out(const Expression *e);
    void set_flags(Owned &place, bool is_there);
    void take(Pattern *p, Type *t, Value address, const Owned *place);
    Owned *own(Type *t, Value address);
    void hold(const Expression &of, Type *t, Value v);
    void consume(size_t first);
    void own_local(Local *local, bool is_there);
    void own_bindings(const Pattern *p, bool is_there = true);
    void bind_owned(Pattern *p, Type *t, Value address);
    bool has_scheduled(size_t first) const;
    void schedule(Owned *value)
    {
        scheduled.push_back({.value = value, .scope = scope});
    }
    /* where what is scheduled now ends */
    uint32_t scope = 0, scope_count = 0;
    uint32_t open_scope()
    {
        const uint32_t outer = scope;
        scope = ++scope_count;
        return outer;
    }
    void drop_scheduled(size_t first, size_t last);
    /* ... of all from `first` on, on the way out of their scopes */
    void drop_leaving(size_t first, Leaves by, Label to = {});
    Leaves leaves_by = Leaves::End;
    Label leaves_to;
    /* ... where those behind them are not there yet */
    void drop_failed(size_t first, size_t last);
    void end_scope(size_t first);
    void leave_block(size_t &first, size_t &last);
    /* what begins before e, whose branches may keep temporaries, and is given
       to end_branches() */
    struct Branches {
        Label unset, start;
        size_t first = 0;
    };
    Branches begin_branches(const Expression &e);
    void end_branch(size_t first);
    void end_branches(const Branches &of);
    void drop_owned(Owned &place);
    void drop_at(Type *t, Value address);
    void call_drop(Value function, Type *of, Value address);
    void drop_elements(Type *element, Value address, Value at, Value end);
    void drop_parts(Type *t, Value address, Owned *place);
    void drop_partly(Value address, Owned &place);
    void drop_array(Type *t, Value address, Owned &place);
    OwnedArray<FlagChange> flag_changes;
    OwnedArray<PartialDrop> partial_drops;
    OwnedArray<uint32_t> flags_asked;
    void ask_flags(const Owned &place);
    void set_flag(Value flag, bool is_there);
    void drop_part(Type *whole, Type *t, Value address, Owned *place,
                   uint32_t variant, uint32_t index);
    void drop_box(Type *t, Value address, Owned *place);
    void free_box(Type *t, Value address);

    /* ---- panics (lower-unwind.cpp) ---- */
    Label unwinds_to();
    Label ends_unwinding();
    size_t leave(const Rest &rest);
    void finish_rest(const Rest &rest);
    Value catch_unwind(Type *definition, const Value *arguments);
    bool unwinds = false;     /* one runs what is scheduled */
    bool aborts = false;      /* no panic leaves the function */
    bool is_cleaning = false; /* the code being made is a pad's */
    Label catches;            /* where the call being made lands */
    Label terminates;
    OwnedArray<Pad> pads;

    /* ---- calls (lower-calls.cpp) ---- */
    Value call(Value callee, List<Type *> parameters, Type *returned,
               const Value *arguments, Value into,
               const OwnedArray<Expression *> *unnamed, bool may_panic = true);
    /* an instance by its definition, arguments as its parameters' values */
    bool copy_known(Type *t, const Value *arguments);
    bool is_measure(const Type &definition) const;
    Value measured(const Type &definition);
    Value call_function(Type *definition, const Value *arguments, Value into);
    Value call_prelude(const char *name, const Value *arguments,
                       Value into = {});
    Value call_generic(const char *name, Type *definition,
                       const Value *arguments, Value into);
    /* ... with t alone */
    Value call_generic_of(const char *name, Type *t, const Value *arguments,
                          Value into);
    Value overflowing(Binary op, Type *definition, const Value *arguments,
                      Value into);
    Value swap_bytes(Type *t, Value x);
    Value evaluate_call(Expression *e, Value into);
    void evaluate_arguments(const Expression &of,
                            const List<Expression *> &items,
                            OwnedArray<Value> &out);
    Value call_callable(Expression *e, Value into);
    /* a reference to a `from` as one to the slice or object `to` */
    Value unsize(Value v, Type *from, Type *to, Value into);
    Value unsize_struct(Value v, Type *from, Type *to, Value into);
    Value call_dispatched(Type *definition, const Value *arguments, Value into);
    Value table_part(Scalar s, Value object, uint32_t part);
    Value table_word(Scalar s, Value table, uint32_t part);
    Value no_more_than(Value align, uint32_t packed);
    Value rounded_up(Value n, Value align);
    Extent extent_of(Type *t, Value length);
    Type *external_tail(Type *t) const;
    Reached field_of(Type *t, const Reached &whole, uint32_t index);
    Value call_closure(Expression *e, Value into);
    Value evaluate_closure(Expression *e, Value into);
    Value call_variadic(Type *callee, const Value *arguments,
                        const OwnedArray<Expression *> &unnamed, Value into);
    Value evaluate_method_call(Expression *e, Value into);
    Value rotated(const char *name, Type *definition, const Value *arguments);
    Value absolute(Type *t, Value x);
    Value compare_bytes(Value x, Value y, Value size);
    Value pointer_parts(Type *definition, const Value *arguments, Value into);
    Value intrinsic(Type *definition, const Value *arguments, Value into);
    Value instruction(const Type &definition, const Value *arguments,
                      Value into);
    void copy_volatile(Value to, Value from, uint64_t size, uint32_t align,
                       bool is_read);
    Value volatile_access(Intrinsic which, Type *t, const Value *arguments,
                          Value into);
    Value unaligned(Intrinsic which, Type *t, const Value *arguments,
                    Value into);
    Value atomic(Type *definition, const Value *arguments, Value into);
    Value update(Intrinsic how, Type *t, const codegen::gen::Place &at,
                 Value with);
    Value updated(Intrinsic how, Type *t, Value old, Value with);
    Value equal_parts(Type *t, Value x, Value y);
    Value order_parts(const Trait &trait, Type *made, Type *t,
                      const Value *arguments, Value into);
    void clone_parts(Type *t, Value from, Value into);
    Value format_parts(Type *t, Value x, Value formatter, Value into);
    void append_name(Name name, OwnedArray<uint8_t> &out) const;

    CrateLowering &crate;
    Program &program;
    Unit &unit;
    TypeTable &types;
    Type *instance;
    /* which of the bodies made this is: a local's slot is one's */
    uint32_t self;
    FunctionBuilder &b;
    const Checks &checks; /* what its crate's functions check */
    bool checks_overflow;
    /* it runs, or may run, as a constant is evaluated: no destructor does
       then */
    bool is_in_constant = false;
    /* a constant's own function: its instructions have places, by which its
       error says where it failed; `noted` is the one now */
    bool notes_places = false;
    uint32_t noted = 0;
    /* the constant whose part a reference is made to, and its data */
    const Expression *shared_base = nullptr;
    Symbol shared_data = 0;
    Type *result = nullptr;
    Value result_address;
    /* the call of the `become` that is made, and whether it comes next */
    const Expression *becomes = nullptr;
    bool becomes_next = false;
    void end_before(const Expression *call);
    /* of each parameter that is passed as an address, that */
    OwnedArray<Value> incoming;
    void pass_in_own(List<Type *> parameters, OwnedArray<Value> &pieces);
    LoopTarget *loops = nullptr;
    OwnedArray<Scheduled> scheduled;
    /* the times a match's guard has been lowered, once for each choice */
    uint32_t guards = 0;
};

} // namespace rust
#endif
