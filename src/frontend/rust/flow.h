/*
 * flow.h: a checked body as a graph of blocks, for what depends on the order in
 * which it runs: whether a variable has a value where it is used, and whether
 * it is moved out of or borrowed there.
 *
 * It is built from the tree the checker leaves (flow.cpp), once for each
 * function, closure and constant, with the generic parameters as they are.  A
 * place is a variable or a part of another place; what happens to places is a
 * list of events, those of a block one after another.
 */
#ifndef VCC_FRONTEND_RUST_FLOW_H
#define VCC_FRONTEND_RUST_FLOW_H

#include "regions.h"

namespace rust
{

/* what a slice pattern names of a slice: FlowPlace::number of a Step::Index,
   which is 0 if it is not known */
struct SlicePart {
    enum class Kind : uint8_t { Any, FromStart, FromEnd, Rest };
    static constexpr uint32_t most = 1023;
    Kind kind = Kind::Any;
    uint32_t first = 0; /* how many are before it */
    uint32_t last = 0;  /* its number from the end, or how many are behind */
    uint32_t least = 0; /* how many there are at least */

    uint32_t number() const
    {
        return static_cast<uint32_t>(kind) | (first << 2) | (last << 12) |
               (least << 22);
    }
    static SlicePart of(uint32_t number)
    {
        return {.kind = static_cast<Kind>(number & 3),
                .first = (number >> 2) & most,
                .last = (number >> 12) & most,
                .least = number >> 22};
    }
    /* no element is of both */
    bool is_apart(const SlicePart &other) const;
};

struct FlowPlace {
    enum class Step : uint8_t {
        Variable,
        Temporary,
        Static,
        Field,       /* the number-th, of a variant if it is an enum's */
        Dereference, /* what a reference, pointer or Box leads to */
        Element,     /* the number-th of an array */
        Index        /* one or more of an array's or slice's */
    };
    Step step = Step::Temporary;
    uint32_t parent = 0; /* 0: none.  (place 0 is not used) */
    uint32_t number = 0;
    const Variant *variant = nullptr;
    Local *local = nullptr;
    const Constant *constant = nullptr; /* a static */
    Type *type = nullptr;
    List<uint32_t> regions;   /* its type's */
    Location at;              /* a temporary's */
    bool is_promoted = false; /* ... which is there as long as the program */
    /* its parts */
    uint32_t first = 0, next = 0;
};

struct FlowEvent {
    enum class Kind : uint8_t {
        Copy,
        Move,
        Borrow, /* shared */
        Change, /* borrowed as mutable */
        Look,   /* which variant it is, or only that it is there */
        Assign,
        Declare,  /* from here on it is there, without a value */
        Set,      /* its first value: a parameter's, a pattern's */
        Make,     /* a value of others: a call's, a struct's */
        Activate, /* the call that a `&mut` receiver was borrowed for */
        Dead      /* a variable or temporary ends, and is dropped */
    };
    Kind kind = Kind::Copy;
    uint32_t place = 0;
    Location at;
    /* a move into a pattern's variable: what is matched (0: another) */
    Location matched;
    /* a borrow that is not written: a method's receiver and the like */
    bool is_implicit = false;
    /* it is in a guard of a `match`, which is not to do it */
    bool is_guarded = false;
    /* a Look for one pattern of a `match`, that nothing else asks of */
    /* a Change: a shared borrow until the call that it is an argument of */
    bool is_kept = false;
    bool is_test = false;
    bool is_captured = false;  /* by a closure, whose body says how */
    bool is_copied = false;    /* a Change by a copy, of a Reborrow type */
    bool is_update = false;    /* a Copy for what is assigned: a += b */
    bool drops = false;        /* Dead: it has a destructor to run */
    bool is_unwinding = false; /* ... after a panic */
    /* the temporary that has what this gives, and those that it uses, in
       Flow::uses: values with lifetimes in their types.  0: none */
    uint32_t result = 0;
    uint32_t first_use = 0, use_count = 0;
    uint32_t loan = 0; /* of a Borrow, a Change or an Activate; 0: none */
};

/* a place that is borrowed */
struct FlowLoan {
    uint32_t place = 0, region = 0;
    uint32_t event = 0;
    /* a receiver's: what it is until the call, the Activate */
    uint32_t active_from = 0;
    bool is_mutable = false, is_captured = false;
    bool is_receiver = false;
    bool is_unique = false; /* Capture::is_unique */
    Location at;
    Location used_at; /* in the closure that captures it */
};

struct FlowBlock {
    uint32_t first = 0, count = 0;
    bool is_reached = false;
    bool is_panic = false; /* a loop's that unwinds */
};

struct FlowEdge {
    uint32_t from = 0, to = 0;
};

/* where a coroutine stops */
struct FlowStop {
    uint32_t block = 0;
    uint32_t event = 0; /* the first one after it */
    /* the future it waits for, and what is evaluated and not used yet */
    List<Type *> types;
};

/* where a function calls itself */
struct FlowCall {
    uint32_t block = 0;
    bool is_tail = false; /* become f() */
};

struct Flow;

/* a graph's edges by the block they leave, or by the one they go into: those of
   block are blocks[first[block]] to blocks[first[block + 1] - 1] */
struct FlowIndex {
    enum class By : uint8_t { From, To };

    OwnedArray<uint32_t> first, blocks;

    FlowIndex(const Flow &flow, By by);
};

struct Flow {
    OwnedArray<FlowPlace> places;
    OwnedArray<FlowEvent> events;
    OwnedArray<FlowBlock> blocks;
    OwnedArray<FlowEdge> edges;
    OwnedArray<FlowLoan> loans; /* (loan 0 is not used) */
    OwnedArray<uint32_t> uses;
    OwnedArray<FlowStop> stops;
    OwnedArray<FlowCall> own_calls;
    /* the calls of methods that no call has as an argument */
    OwnedArray<const Expression *> lent;
    /* the places up to here are of the function's parameters */
    uint32_t parameters = 0;
    /* a body whose generics may be anything: what it is called from */
    Constness called_from = Constness::Never;
    /* const_precise_live_drops: what is moved in parts has no destructor */
    bool has_precise_drops = false;
};

/* what a body's graph is made of */
struct FlowBody {
    /* a function's */
    const Function *function = nullptr;
    /* a closure's; what it captures is a variable of the body */
    const ClosureType *closure = nullptr;
    /* a constant's */
    Expression *value = nullptr;
    const Constant *constant = nullptr;
    /* the function's instance, and what its names are */
    Type *definition = nullptr;
    const Environment *in = nullptr;
};

void build_flow(Program &program, const FlowBody &body, RegionTable &regions,
                Flow &out);
/* E0381, E0382, E0384, E0507 to E0509, E0594 and E0596.  closure: whose body
   it is; null: a function's or constant's */
void check_moves(Program &program, const Flow &flow, const Type *closure);
/* the lint unconditional_recursion of f, which flow is of (recursion.cpp) */
void check_recursion(Unit &unit, const Flow &flow, const Function &f);
/* the lint unreachable_code, in a function or constant and its closures */
void check_reachable(Unit &unit, const FlowBody &body);

/* the lints arithmetic_overflow and unconditional_panic (known-panics.cpp) */
void check_known_panics(Program &program, const FlowBody &body);
/* Expression::held of the coroutine whose body it is (held-types.cpp).  in: the
   function, whose arguments are its parameters */
void find_held(Program &program, const Flow &flow, const Type *closure,
               const Type *in);
/* the lints unused_variables, unused_assignments and unused_mut */
void check_unused(Program &program, const Flow &flow, const Type *closure);
/* ... that nothing in its body or the closures there does what they ask for */
void report_unused(Unit &unit, const Local &local);
/* the lints unused_must_use and path_statements of `value;` (must-use.cpp) */
void report_discarded(Program &program, const Expression *value);
/* the lint must_not_suspend of a type that a coroutine has where it stops */
void report_held(Program &program, Type *t, Location at);
/* (discarded.cpp) */
void report_let(Program &program, const Statement &s);
void report_statement(Program &program, const Expression &e);
void report_loop(Program &program, const Expression &e);
void report_pointers(Program &program, const Flow &flow);
/* ... and of e, which does nothing (useless.cpp) */
void check_useless(Program &program, const Expression &e);
Location starts_at(const Expression &e);
/* the lints non_snake_case and bindings_with_variant_name */
void report_name(Unit &unit, const Local &local);
/* the name says that it is not used: _x */
bool is_ignored(const Unit &unit, const Local &local);
/* a `for<'a>` in the types that are related, or in a bound, is not one for some
   'a only.  before the others: what is one for all is 'static */
void check_placeholders(Unit &unit, RegionTable &regions);
/* E0499, E0502, E0503, E0505, E0506, E0515, E0597, E0626, E0713 and E0716.
   closure: as for check_moves */
void check_loans(Program &program, const Flow &flow, RegionTable &regions,
                 const Type *closure);
/* E0521, E0621, E0700 and "lifetime may not live long enough" */
void check_outlives(Program &program, RegionTable &regions,
                    const FlowBody &body);

/* how the program writes the place, about; false: it has no name */
bool describe_place(const Unit &unit, const Flow &flow, uint32_t place,
                    OwnedArray<char> &out);

/* the temporaries in a `let`'s value that live as long as its variables are
   marked (Expression::is_extended) */
void extend_temporaries(Expression *e);
/* p refers to what it is matched against: let ref x = f() */
bool binds_by_reference(const Pattern *p);

} // namespace rust

#endif
