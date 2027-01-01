/*
 * flow.h: a function body's control-flow graph, as clang's CFG sees it, for the
 * warnings of both front ends that ask what runs before what: -Wreturn-type,
 * -Winvalid-noreturn and the -Wuninitialized family.  A front end walks its
 * own statements and expressions and says here what they do (FlowBuilder); the
 * answers are in flow.cpp.
 */
#pragma once

#include <stdint.h>

#include "common/allocator.h"
#include "common/hash-table.h"
#include "common/owned-array.h"
#include "common/vector.h"

namespace frontend
{

/* a condition's value: clang drops the edge that a constant one never takes */
enum class FlowKnown : uint8_t { No, True, False };

constexpr FlowKnown flow_not(FlowKnown known)
{
    if (known == FlowKnown::No)
        return known;
    return known == FlowKnown::True ? FlowKnown::False : FlowKnown::True;
}

/* what chooses between a block's edges, or the jump that is its only one */
enum class FlowBranch : uint8_t {
    None,
    If,
    Conditional,
    And,
    Or,
    While,
    For,
    RangeFor,
    Do,
    Switch,
    BreakLoop,
    BreakSwitch,
    Goto,
};

/* a statement or an expression, as the front end names it (0: none) */
using FlowOrigin = uint32_t;

/* what a block does with a variable, in order */
struct FlowEvent {
    enum class Kind : uint8_t {
        Use,
        /* in the variable's own initializer */
        UseInOwnInitializer,
        /* passed to a function that may only read it: no use, and no
           initialization either */
        PassConstReference,
        PassConstPointer,
        /* T x = x; alone: no use, and x stays without a value */
        SelfInitialize,
        Declare,
        Initialize,
        /* (a call of a function that returns twice) */
        InitializeAll,
    };
    Kind kind;
    uint32_t variable;
    FlowOrigin at;
    uint32_t next;
};

struct FlowEdge {
    uint32_t to;
    uint32_t next;
    /* a switch's: the label it leads to (0: past the switch) */
    FlowOrigin label;
    /* to a handler: an exception's way, which clang takes for what can be
       reached and not for what has a value */
    bool exceptional;
};

struct FlowBlock {
    static constexpr uint32_t none = UINT32_MAX;
    /* how it ends, where no edge says so */
    enum class End : uint8_t { Open, Return, Stop };
    uint32_t first_event = none, last_event = none;
    /* of a condition the true one first, unless it is never taken */
    uint32_t first_edge = none, last_edge = none;
    uint32_t edges = 0;
    FlowBranch branch = FlowBranch::None;
    End end = End::Open;
    /* the first edge is a condition's true one */
    bool first_is_true = true;
    FlowOrigin origin = 0;
};

struct FlowGraph {
    common::Owned<common::vector<FlowBlock>> blocks;
    common::Owned<common::vector<FlowEdge>> edges;
    common::Owned<common::vector<FlowEvent>> events;
    /* the blocks in the order of the source */
    common::Owned<common::vector<uint32_t>> order;
    /* the variables watched, by what the front end names them */
    common::Owned<common::vector<uint32_t>> variables;
    /* where the body ends */
    uint32_t last = 0;
    /* whether a variable is used otherwise than after it was given a value
       in the same block as it was declared in: there is nothing to solve */
    bool has_doubt = false;
};

class FlowBuilder
{
  public:
    explicit FlowBuilder(FlowGraph &graph);

    uint32_t block();
    /* what follows is in `block` */
    void enter(uint32_t block);
    void jump(uint32_t to, FlowBranch how = FlowBranch::None,
              FlowOrigin at = 0);
    void branch(FlowBranch kind, FlowOrigin at, FlowKnown known, uint32_t yes,
                uint32_t no);
    /* a return, or what does not come back; what follows is not reached */
    void leave(FlowBlock::End end);

    /* ---- variables ---- */
    void event(FlowEvent::Kind kind, uint32_t variable, FlowOrigin at);
    void initialize_all();
    /* watched from here on */
    uint32_t watch(uint32_t name);
    /* its place in the graph's variables, FlowBlock::none of one not watched */
    uint32_t watched(uint32_t name) const;

    /* ---- statements ---- */
    /* the innermost loop's or switch's (none: outside one) */
    struct Targets {
        uint32_t breaks = FlowBlock::none;
        uint32_t continues = FlowBlock::none;
        bool is_switch = false;
    };
    struct Loop {
        uint32_t condition = 0, body = 0, step = 0, after = 0;
        bool is_do = false;
        Targets outer;
    };
    /* while and for: condition() next, then begin_body() */
    Loop begin_loop(bool has_step);
    /* do: its body next */
    Loop begin_do();
    void begin_body(const Loop &loop);
    /* for's increment next; do's condition next */
    void begin_step(const Loop &loop);
    void end_loop(const Loop &loop);
    struct Switch {
        uint32_t head, after;
        /* the block default is in, and the edge of the last label */
        uint32_t default_block = FlowBlock::none;
        FlowOrigin default_label = 0;
        uint32_t last_edge = FlowBlock::none;
        uint32_t last_block = FlowBlock::none;
        /* of what encloses it */
        Targets outer;
    };
    Switch begin_switch(FlowOrigin at);
    /* a case, whose statement is next (not `reached`: its value is not the
       constant that the condition is) */
    void case_label(Switch &of, FlowOrigin at, bool reached = true);
    void default_label(Switch &of, FlowOrigin at);
    /* `covered`: its cases are all the values there are */
    void end_switch(const Switch &of, bool covered);
    void break_out(FlowOrigin at);
    void continue_loop();
    /* a goto to a label, by what the front end names it */
    void go_to(uint32_t label, FlowOrigin at);
    void label(uint32_t label);
    void finish();

    FlowGraph &graph;
    uint32_t current = 0;
    Targets targets;

    /* an exception may lead from here to `handler` */
    void handled_by(uint32_t handler);

  private:
    uint32_t edge(uint32_t from, uint32_t to, FlowOrigin label = 0);
    uint32_t label_block(uint32_t label);
    common::Owned<common::unordered_map<uint32_t, uint32_t>> labels, places;
    /* of each variable, the block it was declared in, until it has a value
       there: then settled(), up to a label, where a jump may have passed
       its declaration */
    common::Owned<common::vector<uint32_t>> pending;
    uint32_t jumps = 0;
    uint32_t settled() const
    {
        return UINT32_MAX - 1 - jumps;
    }
};

/* clang's CheckFallThrough: whether control reaches the body's end */
enum class FlowEnd : uint8_t { Never, Sometimes, Always };
FlowEnd flow_end(const FlowGraph &graph);

/* one way to the body's end, by the choices that lead there */
struct FlowStep {
    FlowBranch branch;
    FlowOrigin origin;
    /* a switch's label (0: no case matches) */
    FlowOrigin label;
    bool taken;
};
/* ... empty when a goto is on the way */
void flow_path_to_end(const FlowGraph &graph, common::vector<FlowStep> &steps);

/* a variable read where it may have no value */
struct FlowUse {
    /* in clang's order: the last is the one reported */
    enum class Kind : uint8_t {
        Maybe,
        /* whenever one of the causes is chosen */
        Sometimes,
        AfterDeclaration,
        AfterCall,
        Always,
    };
    Kind kind = Kind::Maybe;
    uint32_t variable = 0;
    FlowOrigin at = 0;
    bool in_own_initializer = false;
    /* never given a value, and passed so to a function: of a variable
       that nothing else uses */
    enum class Passed : uint8_t { No, ConstReference, ConstPointer };
    Passed passed = Passed::No;
};

class FlowClient
{
  public:
    /* one for a variable, in clang's order */
    virtual void used(const FlowUse &use,
                      common::CheckedSpan<const FlowStep> causes) = 0;

  protected:
    ~FlowClient() = default;
};
/* clang's UninitializedValues */
void flow_uninitialized(const FlowGraph &graph, FlowClient &client);

/* the warning about a cause: "variable '%s' is used uninitialized whenever "
   and this, and the note how to remove the condition */
struct FlowCauseText {
    /* (null: no cause clang names) */
    const char *whenever = {};
    /* (null: none) */
    const char *remove = {};
};
FlowCauseText flow_cause_text(const FlowStep &cause, bool is_default);

} // namespace frontend
