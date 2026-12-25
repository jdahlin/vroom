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

#include "program.h"

namespace rust
{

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
        Declare, /* from here on it is there, without a value */
        Set      /* its first value: a parameter's, a pattern's */
    };
    Kind kind = Kind::Copy;
    uint32_t place = 0;
    Location at;
    /* a move into a pattern's variable: what is matched (0: another) */
    Location matched;
    /* a borrow that is not written: a method's receiver and the like */
    bool is_implicit = false;
    bool is_captured = false; /* by a closure, whose body says how */
};

struct FlowBlock {
    uint32_t first = 0, count = 0;
    bool is_reached = false;
};

struct FlowEdge {
    uint32_t from = 0, to = 0;
};

struct Flow {
    OwnedArray<FlowPlace> places;
    OwnedArray<FlowEvent> events;
    OwnedArray<FlowBlock> blocks;
    OwnedArray<FlowEdge> edges;
};

/* what a body's graph is made of */
struct FlowBody {
    /* a function's */
    const Function *function = nullptr;
    /* a closure's; what it captures is a variable of the body */
    const ClosureType *closure = nullptr;
    /* a constant's */
    Expression *value = nullptr;
};

void build_flow(Program &program, const FlowBody &body, Flow &out);
/* E0381, E0382, E0384, E0507 to E0509, E0594 and E0596.  closure: whose body
   it is; null: a function's or constant's */
void check_moves(Program &program, const Flow &flow, const Type *closure);

} // namespace rust

#endif
