/* vcc front end: clang's warnings about what runs before what: -Wreturn-type and
   -Winvalid-noreturn, and the -Wuninitialized family.  The graph and its
   questions are both languages' (frontend/flow.h) */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include <utility>
#include "common/attributes.h"
#include "common/literal.h"
#include "frontend/flow.h"
#include "port/stack-guard.h"

module cc;

import :internal;

extern "C++" {

namespace cc
{

using frontend::FlowBlock;
using frontend::FlowBranch;
using frontend::FlowBuilder;
using frontend::FlowEvent;
using frontend::FlowGraph;
using frontend::FlowKnown;
using frontend::FlowStep;
using frontend::FlowUse;

/* ---- conditions ---- */

/* the condition can be a constant (condition_value's cases): most are not, and eval is not free */
static bool condition_may_be_constant(Context *c, uint32_t n)
{

    if (!n)
        return true;
    const Node *x = node_at(c, n);
    switch (x->op) {
    case AstNodeKind::Number:
    case AstNodeKind::FloatNumber:
    case AstNodeKind::String:
    case AstNodeKind::LabelAddress:
        return true;
    case AstNodeKind::Variable:
        return (ast_type_qualifiers(c->syms[x->a].ty) & AstQualifierConst) ||
               type_kind(c, x->ty) == AstTypeKind::Array ||
               type_kind(c, x->ty) == AstTypeKind::Function;
    case AstNodeKind::Address:
        return true; /* (&global, &x->f) */
    case AstNodeKind::Cast:
    case AstNodeKind::Unary:
        return condition_may_be_constant(c, x->a);
    case AstNodeKind::Binary:
    case AstNodeKind::Comma:
        return condition_may_be_constant(c, x->a) &&
               condition_may_be_constant(c, x->b);
    case AstNodeKind::LogicalAnd:
    case AstNodeKind::LogicalOr:
        return condition_may_be_constant(c, x->a) ||
               condition_may_be_constant(c, x->b);
    case AstNodeKind::Conditional:
        return condition_may_be_constant(c, x->a) ||
               (condition_may_be_constant(c, x->b) &&
                condition_may_be_constant(c, x->c));
    case AstNodeKind::Builtin:
        return true;
    default:
        return false;
    }
}

/* a condition's constant value: 1 true, 0 false, -1 not constant (clang's CFG prunes
   the branches of a constant condition) */
static int condition_value(Context *c, uint32_t n)
{
    Value v{};

    if (!n)
        return 1; /* for (;;) */
    if (!condition_may_be_constant(c, n))
        return -1;
    if (eval(c, n, &v)) {
        if (v.kind == ValueKind::Integer) {
            return static_cast<int>(v.i != 0);
        }
        return -1;
    }
    /* clang's CFG (tryEvaluateBool): one decided side of || / &&, and a const variable
	   with a constant initializer ("static const bool f = false;") */
    const Node *x = node_at(c, n);
    while (x->op == AstNodeKind::Cast)
        x = node_at(c, x->a);
    switch (x->op) {
    case AstNodeKind::LogicalOr:
    case AstNodeKind::LogicalAnd: {
        int a = condition_value(c, x->a), b = condition_value(c, x->b),
            d = x->op == AstNodeKind::LogicalOr;

        if (a == d || b == d)
            return d;
        if (a == !d && b == !d) {
            return static_cast<int>(!d);
        }
        return -1;
    }
    case AstNodeKind::Unary: {
        int a =
            x->aux == lex::LexTokenExclamation ? condition_value(c, x->a) : -1;

        if (a < 0) {
            return -1;
        }
        return static_cast<int>(!a);
    }
    case AstNodeKind::Variable: {
        const Sym *y = &c->syms[x->a];

        if (y->kind == AstSymbolKind::Variable &&
            (ast_type_qualifiers(y->ty) & AstQualifierConst) &&
            !(ast_type_qualifiers(y->ty) & AstQualifierVolatile) && y->body &&
            type_is_integer(c, y->ty) && eval(c, y->body, &v) &&
            v.kind == ValueKind::Integer)
            return v.i != 0;
        return -1;
    }
    default:
        return -1;
    }
}

/* the case values of a switch body (not of nested switches) */
static void switch_case_values(Context *c, uint32_t n, I128 *v, uint32_t *nv,
                               uint32_t max)
{

    if (!n)
        return;
    const Node *x = node_at(c, n);
    switch (x->op) {
    case AstNodeKind::Case:
        if (c->ipool[x->a] == c->ipool[x->b] && *nv < max)
            v[(*nv)++] = c->ipool[x->a];
        else
            *nv = max + 1; /* a range: not counted */
        switch_case_values(c, x->c, v, nv, max);
        return;
    case AstNodeKind::Block:
        for (uint32_t i = 0; i < x->c; i++)
            switch_case_values(c, c->lists[x->b + i], v, nv, max);
        return;
    case AstNodeKind::Label:
    case AstNodeKind::Default:
        switch_case_values(c, x->c, v, nv, max);
        return;
    case AstNodeKind::If:
        switch_case_values(c, x->b, v, nv, max),
            switch_case_values(c, x->c, v, nv, max);
        return;
    case AstNodeKind::While:
    case AstNodeKind::Do:
        switch_case_values(c, x->b, v, nv, max);
        return;
    case AstNodeKind::For:
        switch_case_values(c, c->lists[x->c + 1], v, nv, max);
        return;
    default:
        return;
    }
}

/* clang's CFG: a switch on an enum whose cases name every enumerator has no edge past it */
static bool switch_is_enum_covered(Context *c, const Node *sw)
{
    const Node *x = node_at(c, sw->a);
    std::array<I128, 256> v;
    uint32_t nv = 0;

    while (x->op == AstNodeKind::Cast)
        x = node_at(c, x->a);
    if (type_kind(c, x->ty) != AstTypeKind::Enum)
        return false;
    const Tag *g = &c->types.tags[type_at(c, x->ty)->aux];
    if (!g->nenum)
        return false;
    switch_case_values(c, sw->b, v.data(), &nv, 256);
    if (nv > 256)
        return false;
    for (uint32_t i = 0; i < g->nenum; i++) {
        I128 e = c->syms[c->lists[g->enums + i]].val;
        bool found = false;

        for (uint32_t k = 0; k < nv && !found; k++)
            found = v[k] == e;
        if (!found)
            return false;
    }
    return true;
}

/* ---- the body as a graph ---- */

namespace
{

class BodyFlow
{
  public:
    BodyFlow(Context *c, FlowGraph &graph, uint32_t first_label)
        : c(c), first_label(first_label), flow(graph)
    {
    }
    /* whether variables are followed */
    bool variables = false;
    /* a condition is one choice, its && and || not choices of their own */
    bool whole_conditions = false;
    /* too deep for the stack: no answer */
    bool refused = false;

    void statement(uint32_t n);
    void finish()
    {
        flow.finish();
    }
    void watch(uint32_t symbol)
    {
        flow.watch(symbol);
    }

  private:
    void value(uint32_t e, bool ignored = false);
    void lvalue(uint32_t e);
    void arguments(const Node *x);
    void declaration(const Node *x);
    void loop(const Node *x, uint32_t n);
    void switched(const Node *x, uint32_t n);
    void assembly(const AstAsmStatement *a);
    void condition(uint32_t e, uint32_t yes, uint32_t no, FlowBranch kind,
                   uint32_t at);
    void logical(const Node *x, uint32_t e, uint32_t yes, uint32_t no);
    void read(uint32_t n);
    void write(uint32_t n);
    /* the variable whose member or part `e` is, 0 of another */
    uint32_t part_of(uint32_t e) const;
    FlowKnown known(uint32_t e) const
    {
        int k = condition_value(c, e);
        if (k < 0)
            return FlowKnown::No;
        return k ? FlowKnown::True : FlowKnown::False;
    }
    bool returns_twice(const Sym *f) const
    {
        const Attrs *attributes = symbol_attributes(c, f);
        std::string_view name(identifier_string(f->name),
                              static_cast<size_t>(identifier_length(f->name)));
        return (attributes &&
                (attributes->flags & CcAttributeFlagTailReturnsTwice)) ||
               name == "setjmp" || name == "_setjmp" || name == "sigsetjmp" ||
               name == "__sigsetjmp" || name == "vfork";
    }
    bool is_variable(uint32_t e) const
    {
        return e && node_at(c, e)->op == AstNodeKind::Variable;
    }

    Context *c;
    uint32_t first_label;
    FlowBuilder flow;
    /* the variable whose initializer is walked */
    uint32_t initializing = 0;
    /* the innermost switch, and its condition's value */
    FlowBuilder::Switch *in_switch{};
    bool is_constant = false, is_matched = false;
    I128 constant = 0;
};

uint32_t BodyFlow::part_of(uint32_t e) const
{
    while (e && (node_at(c, e)->op == AstNodeKind::Member ||
                 node_at(c, e)->op == AstNodeKind::Unary))
        e = node_at(c, e)->a;
    return is_variable(e) ? e : 0;
}

void BodyFlow::read(uint32_t n)
{
    uint32_t symbol = node_at(c, n)->a;

    if (!variables)
        return;
    if (symbol == initializing) {
        flow.event(FlowEvent::Kind::UseInOwnInitializer, flow.watch(symbol), n);
        return;
    }
    if (uint32_t v = flow.watched(symbol); v != FlowBlock::none)
        flow.event(FlowEvent::Kind::Use, v, n);
}

void BodyFlow::write(uint32_t n)
{
    if (!variables)
        return;
    if (uint32_t v = flow.watched(node_at(c, n)->a); v != FlowBlock::none)
        flow.event(FlowEvent::Kind::Initialize, v, n);
}

/* an assigned operand: a variable is not read, anything else is */
void BodyFlow::lvalue(uint32_t e)
{
    while (e && (node_at(c, e)->op == AstNodeKind::Member ||
                 node_at(c, e)->op == AstNodeKind::Unary))
        e = node_at(c, e)->a;
    if (e && !is_variable(e))
        value(e);
}

/* `e`, whose value chooses */
void BodyFlow::condition(uint32_t e, uint32_t yes, uint32_t no, FlowBranch kind,
                         uint32_t at)
{
    uint32_t inner = e;

    while (inner && node_at(c, inner)->op == AstNodeKind::Cast &&
           node_at(c, inner)->cast_kind() == AstCastKind::Bool)
        inner = node_at(c, inner)->a;
    const Node *x = node_at(c, inner);
    if (!whole_conditions && inner &&
        (x->op == AstNodeKind::LogicalAnd || x->op == AstNodeKind::LogicalOr)) {
        logical(x, inner, yes, no);
        FlowKnown right = known(x->b);
        if (right == FlowKnown::No)
            right = known(inner);
        flow.branch(kind, at, right, yes, no);
        return;
    }
    value(e);
    flow.branch(kind, at, known(e), yes, no);
}

/* the operands of && and ||, up to the choice the right one makes */
void BodyFlow::logical(const Node *x, uint32_t e, uint32_t yes, uint32_t no)
{
    uint32_t right = flow.block();

    if (x->op == AstNodeKind::LogicalAnd)
        condition(x->a, right, no, FlowBranch::And, e);
    else
        condition(x->a, yes, right, FlowBranch::Or, e);
    flow.enter(right);
    value(x->b);
}

/* &v for a pointer-to-const parameter: neither a use nor an initialization
   (-Wuninitialized-const-pointer) */
void BodyFlow::arguments(const Node *x)
{
    AstQualifiedType called = canon(c, node_at(c, x->a)->ty);
    if (type_kind(c, called) == AstTypeKind::Pointer)
        called = canon(c, type_at(c, called)->base);
    uint32_t parameters = 0;
    if (type_kind(c, called) == AstTypeKind::Function)
        parameters = type_at(c, called)->n;
    for (uint32_t i = 0; i < x->c; i++) {
        uint32_t a = c->lists[x->b + i], of = a;
        while (node_at(c, of)->op == AstNodeKind::Cast)
            of = node_at(c, of)->a;
        bool is_const = false;
        if (i < parameters && node_at(c, of)->op == AstNodeKind::Address &&
            is_variable(node_at(c, of)->a)) {
            AstQualifiedType to =
                canon(c, c->types.params[type_at(c, called)->aux + i]);
            is_const =
                type_kind(c, to) == AstTypeKind::Pointer &&
                (ast_type_qualifiers(type_at(c, to)->base) & AstQualifierConst);
        }
        if (!is_const) {
            value(a);
            continue;
        }
        uint32_t named = node_at(c, of)->a;
        uint32_t v = flow.watched(node_at(c, named)->a);
        if (variables && v != FlowBlock::none)
            flow.event(FlowEvent::Kind::PassConstPointer, v, named);
    }
}

void BodyFlow::value(uint32_t e, bool ignored)
{
    if (!e)
        return;
    if (port::stack_guard_low()) [[unlikely]] {
        refused = true;
        return;
    }
    const Node *x = node_at(c, e);
    switch (x->op) {
    case AstNodeKind::Variable:
        if (!ignored)
            read(e);
        return;
    case AstNodeKind::Assign: {
        /* (__real/__imag of a _Complex variable: initializes it, as clang) */
        uint32_t v = part_of(x->a);

        if (x->aux)
            value(x->a);
        value(x->b);
        if (!x->aux)
            lvalue(x->a);
        if (v)
            write(v);
        return;
    }
    case AstNodeKind::PreIncrement:
    case AstNodeKind::PreDecrement:
    case AstNodeKind::PostIncrement:
    case AstNodeKind::PostDecrement:
        value(x->a);
        if (is_variable(x->a))
            write(x->a);
        return;
    case AstNodeKind::Address:
        /* (escapes: initialized from here on) */
        if (uint32_t v = part_of(x->a))
            write(v);
        else
            lvalue(x->a);
        return;
    case AstNodeKind::Cast:
        value(x->a, x->cast_kind() == AstCastKind::Void);
        return;
    case AstNodeKind::Call: {
        uint32_t f = x->a;

        value(f);
        arguments(x);
        while (node_at(c, f)->op == AstNodeKind::Cast)
            f = node_at(c, f)->a;
        /* (a call through a pointer to a noreturn function type is not followed) */
        if (is_variable(f) &&
            (c->syms[node_at(c, f)->a].flags & AstSymbolFlagNoreturn))
            flow.leave(FlowBlock::End::Stop);
        else if (is_variable(f) && returns_twice(&c->syms[node_at(c, f)->a]))
            flow.initialize_all();
        return;
    }
    case AstNodeKind::Builtin:
        for (uint32_t i = 0; i < x->c; i++) {
            uint32_t a = c->lists[x->b + i];

            if (i == 0 && (x->builtin_id() == BuiltinId::VaStart ||
                           x->builtin_id() == BuiltinId::VaCopy)) {
                while (node_at(c, a)->op == AstNodeKind::Cast ||
                       node_at(c, a)->op == AstNodeKind::Address)
                    a = node_at(c, a)->a;
                if (is_variable(a)) {
                    write(a); /* (they initialize their va_list) */
                    continue;
                }
            }
            value(a);
        }
        if (builtin_is_noreturn(c, x))
            flow.leave(FlowBlock::End::Stop);
        return;
    case AstNodeKind::Conditional: {
        uint32_t yes = flow.block(), no = flow.block(), after = flow.block();

        condition(x->a, yes, no, FlowBranch::Conditional, e);
        flow.enter(yes);
        value(x->b, ignored);
        flow.jump(after);
        flow.enter(no);
        value(x->c, ignored);
        flow.jump(after);
        flow.enter(after);
        return;
    }
    case AstNodeKind::LogicalAnd:
    case AstNodeKind::LogicalOr: {
        uint32_t after = flow.block();

        logical(x, e, after, after);
        flow.jump(after);
        flow.enter(after);
        return;
    }
    case AstNodeKind::Comma:
        value(x->a, true);
        value(x->b, ignored);
        return;
    case AstNodeKind::Binary:
    case AstNodeKind::Complex:
    case AstNodeKind::Index:
        value(x->a);
        value(x->b);
        return;
    case AstNodeKind::Unary:
    case AstNodeKind::Dereference:
    case AstNodeKind::VaArg:
    case AstNodeKind::CompoundLiteral:
        value(x->a);
        return;
    case AstNodeKind::Member:
        /* s.m of a struct variable: no use, and initialized from here on (clang);
           a _Complex part is a use */
        if (is_variable(x->a) && type_is_record(c, node_at(c, x->a)->ty) &&
            !type_is_complex(c, node_at(c, x->a)->ty))
            write(x->a);
        else
            value(x->a);
        return;
    case AstNodeKind::StatementExpression:
        statement(x->a);
        return;
    case AstNodeKind::Initializer: {
        uint32_t stride = x->aux == 1 ? 3 : 1;

        for (uint32_t i = 0; i < x->c; i++)
            value(c->lists[x->b + stride * i + stride - 1]);
        return;
    }
    default:
        return;
    }
}

void BodyFlow::declaration(const Node *x)
{
    uint32_t v = flow.watched(x->a), e = x->b;

    if (!variables) {
        value(e);
        return;
    }
    if (!e) {
        if (v != FlowBlock::none)
            flow.event(FlowEvent::Kind::Declare, v, 0);
        return;
    }
    bool is_tracked = uninitialized_is_tracked(c, c->syms[x->a].ty);
    while (node_at(c, e)->op == AstNodeKind::Cast &&
           node_at(c, e)->cast_kind() == AstCastKind::Nop)
        e = node_at(c, e)->a;
    if (is_tracked && is_variable(e) && node_at(c, e)->a == x->a) {
        flow.event(FlowEvent::Kind::SelfInitialize, flow.watch(x->a), e);
        return;
    }
    uint32_t outer = initializing;
    initializing = is_tracked ? x->a : 0;
    value(x->b);
    initializing = outer;
    if (v = flow.watched(x->a); v != FlowBlock::none)
        flow.event(FlowEvent::Kind::Initialize, v, 0);
}

void BodyFlow::loop(const Node *x, uint32_t n)
{
    if (x->op == AstNodeKind::Do) {
        FlowBuilder::Loop of = flow.begin_do();
        statement(x->b);
        flow.begin_step(of);
        value(x->a);
        flow.branch(FlowBranch::Do, n, known(x->a), of.body, of.after);
        flow.end_loop(of);
        return;
    }
    bool is_for = x->op == AstNodeKind::For;
    uint32_t step = 0, body = x->b, test = x->a;
    if (is_for) {
        statement(x->a);
        test = x->b;
        step = c->lists[x->c], body = c->lists[x->c + 1];
    }
    FlowBuilder::Loop of = flow.begin_loop(step != 0);
    condition(test, of.body, of.after,
              is_for ? FlowBranch::For : FlowBranch::While, n);
    flow.begin_body(of);
    statement(body);
    if (step) {
        flow.begin_step(of);
        value(step, true);
    }
    flow.end_loop(of);
}

/* one of the switch body's own case labels (not a nested switch's) matches v */
bool case_matches(Context *c, uint32_t n, I128 v)
{
    if (!n)
        return false;
    const Node *x = node_at(c, n);
    switch (x->op) {
    case AstNodeKind::Block:
        for (uint32_t i = 0; i < x->c; i++)
            if (case_matches(c, c->lists[x->b + i], v))
                return true;
        return false;
    case AstNodeKind::Case:
        return (v >= c->ipool[x->a] && v <= c->ipool[x->b]) ||
               case_matches(c, x->c, v);
    case AstNodeKind::Default:
    case AstNodeKind::Label:
        return case_matches(c, x->c, v);
    case AstNodeKind::If:
        return case_matches(c, x->b, v) || case_matches(c, x->c, v);
    case AstNodeKind::While:
    case AstNodeKind::Do:
        return case_matches(c, x->b, v);
    case AstNodeKind::For:
        return case_matches(c, c->lists[x->c + 1], v);
    default:
        return false;
    }
}

void BodyFlow::switched(const Node *x, uint32_t n)
{
    Value cv{};

    value(x->a);
    FlowBuilder::Switch of = flow.begin_switch(n);
    FlowBuilder::Switch *outer = std::exchange(in_switch, &of);
    bool outer_constant = is_constant, outer_matched = is_matched;
    I128 outer_value = constant;
    is_constant = condition_may_be_constant(c, x->a) && eval(c, x->a, &cv) &&
                  cv.kind == ValueKind::Integer;
    constant = is_constant ? cv.i : 0;
    is_matched = is_constant && case_matches(c, x->b, constant);
    statement(x->b);
    flow.end_switch(of, is_matched || switch_is_enum_covered(c, x));
    in_switch = outer;
    is_constant = outer_constant, is_matched = outer_matched;
    constant = outer_value;
}

void BodyFlow::assembly(const AstAsmStatement *a)
{
    for (uint32_t i = a->nout; i < a->nout + a->nin; i++)
        value(a->ops[i].expr);
    /* (clang: a "+" operand is not a use, -Wuninitialized) */
    for (const auto &operand : common::vspan(a->ops, a->nout)) {
        if (is_variable(operand.expr))
            write(operand.expr);
        else
            lvalue(operand.expr);
    }
    if (!a->nlabel)
        return;
    uint32_t after = flow.block();
    for (auto entry : a->labels_range())
        flow.go_to(entry, 0);
    flow.jump(after);
    flow.enter(after);
}

void BodyFlow::statement(uint32_t n)
{
    if (!n)
        return;
    if (port::stack_guard_low()) [[unlikely]] {
        refused = true;
        return;
    }
    const Node *x = node_at(c, n);
    if (x->op < AstNodeKind::Block) {
        value(n, true);
        return;
    }
    switch (x->op) {
    case AstNodeKind::Block:
        for (uint32_t i = 0; i < x->c; i++)
            statement(c->lists[x->b + i]);
        return;
    case AstNodeKind::Expression:
        value(x->a); /* ("x;" is a use) */
        return;
    case AstNodeKind::Declaration:
        declaration(x);
        return;
    case AstNodeKind::Return:
        value(x->a);
        flow.leave(FlowBlock::End::Return);
        return;
    case AstNodeKind::If: {
        uint32_t yes = flow.block(), after = flow.block(), no = after;

        if (x->c)
            no = flow.block();
        condition(x->a, yes, no, FlowBranch::If, n);
        flow.enter(yes);
        statement(x->b);
        flow.jump(after);
        if (x->c) {
            flow.enter(no);
            statement(x->c);
            flow.jump(after);
        }
        flow.enter(after);
        return;
    }
    case AstNodeKind::Do:
    case AstNodeKind::While:
    case AstNodeKind::For:
        loop(x, n);
        return;
    case AstNodeKind::Switch:
        switched(x, n);
        return;
    case AstNodeKind::Case:
        if (in_switch)
            flow.case_label(*in_switch, n,
                            !is_constant || (constant >= c->ipool[x->a] &&
                                             constant <= c->ipool[x->b]));
        statement(x->c);
        return;
    case AstNodeKind::Default:
        if (in_switch)
            flow.default_label(*in_switch, n);
        statement(x->c);
        return;
    case AstNodeKind::Label:
        flow.label(x->a);
        statement(x->c);
        return;
    case AstNodeKind::Goto:
        flow.go_to(x->a, n);
        flow.enter(flow.block());
        return;
    case AstNodeKind::GotoIndirect:
        value(x->a);
        for (uint32_t l = first_label; l < c->nlabel; l++)
            if (c->labels[l].addr_taken)
                flow.go_to(l, n);
        flow.enter(flow.block());
        return;
    case AstNodeKind::Break:
        flow.break_out(n);
        return;
    case AstNodeKind::Continue:
        flow.continue_loop();
        return;
    case AstNodeKind::Asm:
        assembly(&c->asms[x->a]);
        return;
    default:
        return;
    }
}

} // namespace

/* ---- -Wreturn-type ---- */

struct PathLabel {
    diag::Span at;
    const char *text;
    /* after the source at `at`, in quotes */
    bool is_quoted;
};

static PathLabel path_label(Context *c, const FlowStep &step)
{
    const Node *x = node_at(c, step.origin);
    diag::Span token = {.b = x->loc, .e = pp::token_end_find(c->p, x->loc)};

    switch (step.branch) {
    case FlowBranch::Switch:
        if (!step.label)
            return {.at = node_range(c, x->a),
                    .text = "matches no case",
                    .is_quoted = true};
        x = node_at(c, step.label);
        return {.at = {.b = x->loc, .e = pp::token_end_find(c->p, x->loc)},
                .text = x->op == AstNodeKind::Case
                            ? "the switch jumps to this case"
                            : "the switch jumps to 'default'",
                .is_quoted = false};
    case FlowBranch::BreakLoop:
        return {.at = token,
                .text = "this 'break' leaves the loop",
                .is_quoted = false};
    case FlowBranch::BreakSwitch:
        return {.at = token,
                .text = "this 'break' leaves the switch",
                .is_quoted = false};
    case FlowBranch::While:
    case FlowBranch::Do:
    case FlowBranch::For:
        return {.at = node_range(c, x->op == AstNodeKind::For ? x->b : x->a),
                .text = step.taken ? "is true" : "is false, so the loop ends",
                .is_quoted = true};
    default:
        return {.at = node_range(c, x->a),
                .text = step.taken ? "is true" : "is false",
                .is_quoted = true};
    }
}

/* one way to the closing brace as labels "(1) 'x > 0' is false", ..., the last
   there */
static void path_labels_add(Context *c, uint32_t body, uint32_t first_label,
                            diag::Record *d, uint32_t rbrace, const Sym *y)
{
    /* (made again with each condition whole, as it is shown) */
    FlowGraph graph;
    BodyFlow flow(c, graph, first_label);
    flow.whole_conditions = true;
    flow.statement(body);
    flow.finish();
    common::Owned<common::vector<FlowStep>> steps;
    frontend::flow_path_to_end(graph, steps);
    std::array<PathLabel, 12> labels;
    std::array<char, 160> buf;
    uint32_t n = steps.size();
    if (flow.refused || !n || n > labels.size())
        return;
    /* in the order of the source */
    for (uint32_t i = 0; i < n; i++) {
        PathLabel made = path_label(c, steps[i]);
        uint32_t at = i;
        for (; at > 0 && labels[at - 1].at.b > made.at.b; at--)
            labels[at] = labels[at - 1];
        labels[at] = made;
    }
    for (uint32_t i = 0; i < n; i++) {
        const PathLabel &label = labels[i];
        size_t len = 0;
        const char *t = {};
        if (label.is_quoted)
            t = pp::source_text(c->p, label.at.b, label.at.e, &len);
        if (!label.is_quoted)
            snprintf(buf.data(), sizeof buf, "(%u) %s", i + 1, label.text);
        else if (t && len <= 48 && !memchr(t, '\n', len))
            snprintf(buf.data(), sizeof buf, "(%u) '%.*s' %s", i + 1,
                     static_cast<int>(len), t, label.text);
        else
            snprintf(buf.data(), sizeof buf, "(%u) the condition %s", i + 1,
                     label.text);
        diag::record_label_add(pp::diagnostics(c->p), d, label.at.b, label.at.e,
                               buf.data());
    }
    snprintf(buf.data(), sizeof buf, "(%u) '%.*s' ends here without a return",
             n + 1, identifier_length(y->name), identifier_string(y->name));
    diag::record_label_add(pp::diagnostics(c->p), d, rbrace, rbrace + 1,
                           buf.data());
}

/* clang's -Wreturn-type at the body's closing brace; with returns on some
   paths, one path that has none is shown as numbered steps */
VNOINLINE static void return_type_warn(Context *c, uint32_t s, uint32_t body,
                                       uint32_t rbrace, uint32_t first_label,
                                       frontend::FlowEnd end)
{
    const Sym *y = &c->syms[s];
    diag::Record *d = report_warning_begin(
        c, "return-type", true, {}, rbrace,
        end == frontend::FlowEnd::Sometimes
            ? "non-void function does not return a value in all control paths"
            : "non-void function does not return a value");

    if (!d)
        return;
    if (end == frontend::FlowEnd::Sometimes)
        path_labels_add(c, body, first_label, d, rbrace, y);
    diag::record_help_set(pp::diagnostics(c->p), d,
                          "'%.*s' returns '%s': end it with a return statement",
                          identifier_length(y->name),
                          identifier_string(y->name),
                          tyname(c, type_at(c, y->ty)->base));
    diag::record_emit(pp::diagnostics(c->p), d);
}

/* ---- -Wuninitialized ---- */

/* a case label's value, default's keyword: the warning's range */
static diag::Span case_range(Context *c, uint32_t n)
{
    uint32_t b = node_at(c, n)->loc;
    size_t len = 0;
    const char *t = {};
    size_t i = 0, e = 0;

    for (uint32_t n2 = 256; !t && n2 >= 8;
         n2 /= 2) /* (near the end of the file) */
        t = pp::source_text(c->p, b, b + n2, &len);

    if (node_at(c, n)->op == AstNodeKind::Default || !t)
        return VCC_LITERAL(diag::Span, b, b + 7);
    if (len > 4 && !memcmp(t, "case", 4))
        i = 4;
    while (i < len && (t[i] == ' ' || t[i] == '\t'))
        i++;
    for (e = i; e < len && t[e] != ':' && t[e] != '\n'; e++)
        ;
    while (e > i && (t[e - 1] == ' ' || t[e - 1] == '\t'))
        e--;
    return VCC_LITERAL(diag::Span, b + (uint32_t)i, b + (uint32_t)e);
}

/* the end of a then/else statement as clang's getEndLoc: an expression statement ends with its expression */
static uint32_t statement_end(Context *c, uint32_t n)
{
    if (node_at(c, n)->op == AstNodeKind::Expression && node_at(c, n)->a)
        return node_range_bare(c, node_at(c, n)->a).e;
    return pp::token_end_find(c->p, c->span[n].e);
}

static const char *zero_initializer_text(Context *c, AstQualifiedType t)
{
    AstTypeKind k = type_kind(c, canon(c, t));

    if (k == AstTypeKind::Enum ||
        ((k == AstTypeKind::Struct || k == AstTypeKind::Union) &&
         !type_is_complex(c, t)))
        return {};
    if (k >= AstTypeKind::Bfloat16 && k <= AstTypeKind::Float128)
        return " = 0.0";
    if (k == AstTypeKind::Bool &&
        pp::macro_id_is_defined(c->p, port::intern_cstr("false")))
        return " = false";
    if (k == AstTypeKind::Pointer &&
        pp::macro_id_is_defined(c->p, port::intern_cstr("NULL")))
        return " = NULL";
    if (k == AstTypeKind::Char || k == AstTypeKind::SignedChar ||
        k == AstTypeKind::UnsignedChar)
        return " = '\\0'";
    return " = 0";
}

namespace
{

constexpr auto sometimes_groups =
    std::to_array<const char *const>({"uninitialized", "all", "most"});

class UninitializedReport final : public frontend::FlowClient
{
  public:
    UninitializedReport(Context *c, uint32_t function)
        : c(c), function(function)
    {
    }
    void used(const FlowUse &use,
              common::CheckedSpan<const FlowStep> causes) override;

  private:
    bool sometimes(uint32_t symbol, uint32_t at, uint32_t where,
                   diag::Spans ranges, const char *whenever) const;
    bool caused(const FlowUse &use, const FlowStep &cause) const;
    diag::Info removal(const FlowStep &cause, std::array<diag::Span, 2> &r,
                       diag::Fixit &fix) const;
    void declared(uint32_t symbol) const;

    Context *c;
    uint32_t function;
};

/* "variable 'x' is used uninitialized whenever ...", and its use `at` */
bool UninitializedReport::sometimes(uint32_t symbol, uint32_t at,
                                    uint32_t where, diag::Spans ranges,
                                    const char *whenever) const
{
    const Sym *y = &c->syms[symbol];
    diag::Span used = node_range_bare(c, at);

    if (!report_warning(
            c, "sometimes-uninitialized", true, sometimes_groups, where, ranges,
            {}, "variable '%.*s' is used uninitialized whenever %s",
            identifier_length(y->name), identifier_string(y->name), whenever))
        return false;
    diag::Info d = {.what = "note",
                    .loc = node_at(c, at)->loc,
                    .r = common::vspan(&used, 1)};
    diag::report_extended(pp::diagnostics(c->p), &d,
                          "uninitialized use occurs here");
    return true;
}

/* what to take out of the source, where the cause's condition is constant */
diag::Info UninitializedReport::removal(const FlowStep &cause,
                                        std::array<diag::Span, 2> &r,
                                        diag::Fixit &fix) const
{
    const Node *x = node_at(c, cause.origin);
    const diag::Span whole = c->span[cause.origin];
    diag::Span test = node_range_bare(c, x->a);
    size_t ranges = 1, fixes = 0;

    switch (cause.branch) {
    case FlowBranch::And:
    case FlowBranch::Or:
        r[0] = {.b = test.b, .e = node_range_bare(c, x->b).b};
        break;
    case FlowBranch::Conditional:
        r[0] = {.b = test.b, .e = node_range_bare(c, x->c).b};
        if (!cause.taken) {
            r[0].e = node_range_bare(c, x->b).b;
            r[1] = {.b = node_range_bare(c, x->b).e,
                    .e = node_range_bare(c, x->c).e};
            ranges = 2;
        }
        break;
    case FlowBranch::If:
        if (!cause.taken) {
            r[0] = {.b = whole.b, .e = c->span[x->b].b};
            if (x->c) { /* (after an expression statement: its ';') */
                r[1] = {.b = node_at(c, x->b)->op == AstNodeKind::Expression
                                 ? c->span[x->b].e
                                 : statement_end(c, x->b),
                        .e = statement_end(c, x->c)};
                ranges = 2;
            }
        } else if (x->c) {
            r[0] = {.b = whole.b, .e = c->span[x->c].b};
        } else { /* (no else: the whole if) */
            r[0] = {.b = whole.b,
                    .e = node_at(c, x->b)->op == AstNodeKind::Block
                             ? statement_end(c, x->b)
                             : c->span[x->b].e};
        }
        break;
    default: /* a loop's condition becomes a constant, but for's is removed */
        if (cause.branch == FlowBranch::For)
            test = node_range_bare(c, x->b);
        r[0] = test;
        fix = {
            .b = test.b, .e = test.e, .s = cause.taken ? "0" : "1", .app = 0};
        fixes = cause.branch != FlowBranch::For || cause.taken;
        break;
    }
    return {.what = "note",
            .loc = r[0].b,
            .r = common::vspan(r.data(), ranges),
            .fx = common::vspan(&fix, fixes)};
}

bool UninitializedReport::caused(const FlowUse &use,
                                 const FlowStep &cause) const
{
    const Node *x = node_at(c, cause.origin);
    bool is_default =
        cause.label && node_at(c, cause.label)->op == AstNodeKind::Default;
    frontend::FlowCauseText text = frontend::flow_cause_text(cause, is_default);
    diag::Span at{};

    if (!text.whenever)
        return false;
    if (cause.branch == FlowBranch::Switch)
        at = case_range(c, cause.label);
    else
        at = node_range_bare(c, cause.branch == FlowBranch::For ? x->b : x->a);
    if (!sometimes(use.variable, use.at, at.b, common::vspan(&at, 1),
                   text.whenever))
        return false;
    if (text.remove) {
        std::array<diag::Span, 2> r;
        diag::Fixit fix{};
        diag::Info d = removal(cause, r, fix);
        diag::next_id = "note_uninit_fixit_remove_cond";
        diag::report_extended(pp::diagnostics(c->p), &d, "%s", text.remove);
    }
    return true;
}

/* the note: how to give it a value, or where it is */
void UninitializedReport::declared(uint32_t symbol) const
{
    const Sym *y = &c->syms[symbol];
    const char *z = zero_initializer_text(c, y->ty);

    if (!z) {
        report_note(c, y->plb ? y->plb : y->loc,
                    "variable '%.*s' is declared here",
                    identifier_length(y->name), identifier_string(y->name));
        return;
    }
    /* the declarator's end: the name, or ')' of a function pointer (not an asm label or attributes) */
    bool fp = type_kind(c, canon(c, y->ty)) == AstTypeKind::Pointer &&
              type_kind(c, canon(c, type_at(c, canon(c, y->ty))->base)) ==
                  AstTypeKind::Function;
    uint32_t e = pp::token_end_find(
        c->p, fp && y->ple && !y->asmname && !y->attrs ? y->ple : y->loc);
    diag::Fixit fx = {.b = e, .e = e, .s = z, .app = 0};
    diag::Info d = {.what = "note", .loc = e, .fx = common::vspan(&fx, 1)};

    diag::report_extended(
        pp::diagnostics(c->p), &d,
        "initialize the variable '%.*s' to silence this warning",
        identifier_length(y->name), identifier_string(y->name));
}

void UninitializedReport::used(const FlowUse &use,
                               common::CheckedSpan<const FlowStep> causes)
{
    const Sym *y = &c->syms[use.variable];
    uint32_t loc = node_at(c, use.at)->loc;
    diag::Span range = node_range_bare(c, use.at);
    diag::Span name = {.b = y->loc, .e = pp::token_end_find(c->p, y->loc)};
    bool shown = false;

    if (use.passed == FlowUse::Passed::ConstPointer) {
        report_warning(c, "uninitialized-const-pointer", false,
                       sometimes_groups, loc, common::vspan(&range, 1), {},
                       "variable '%.*s' is uninitialized when passed as a "
                       "const pointer argument here",
                       identifier_length(y->name), identifier_string(y->name));
        return;
    }
    if (use.in_own_initializer && use.kind != FlowUse::Kind::Maybe) {
        std::array<diag::Span, 2> r = {{name, range}};

        report_warning(c, "uninitialized", false, warning_group_all, loc, r, {},
                       "variable '%.*s' is uninitialized when used within "
                       "its own initialization",
                       identifier_length(y->name), identifier_string(y->name));
        return;
    }
    switch (use.kind) {
    case FlowUse::Kind::Always:
        shown = report_warning(
            c, "uninitialized", false, warning_group_all, loc,
            common::vspan(&range, 1), {},
            "variable '%.*s' is uninitialized when used here",
            identifier_length(y->name), identifier_string(y->name));
        break;
    case FlowUse::Kind::AfterDeclaration:
        shown = sometimes(use.variable, use.at, y->loc, common::vspan(&name, 1),
                          "its declaration is reached");
        break;
    case FlowUse::Kind::AfterCall: {
        const Sym *f = &c->syms[function];
        std::array<char, 160> text;
        diag::Span at = {.b = f->loc, .e = pp::token_end_find(c->p, f->loc)};

        snprintf(text.data(), text.size(), "function '%.*s' is called",
                 identifier_length(f->name), identifier_string(f->name));
        shown = sometimes(use.variable, use.at, f->loc, common::vspan(&at, 1),
                          text.data());
        break;
    }
    case FlowUse::Kind::Sometimes:
        for (const FlowStep &cause : causes)
            shown |= caused(use, cause);
        break;
    case FlowUse::Kind::Maybe:
        shown = report_warning(
            c, "conditional-uninitialized", false, {}, loc,
            common::vspan(&range, 1), {},
            "variable '%.*s' may be uninitialized when used here",
            identifier_length(y->name), identifier_string(y->name));
        break;
    }
    if (shown)
        declared(use.variable);
}

/* (a pragma may turn them on here: each warning asks at its location) */
bool uninitialized_is_wanted(const Context *c)
{
    diag::Engine *d = pp::diagnostics(c->p);

    return diag::warning_state(d, "uninitialized", false, warning_group_all) ||
           diag::warning_state(d, "sometimes-uninitialized", false,
                               sometimes_groups) ||
           diag::warning_state(d, "conditional-uninitialized", false, {}) ||
           diag::warning_state(d, "uninitialized-const-pointer", false,
                               sometimes_groups) ||
           diag::pragma_active(d);
}

} // namespace

/* ---- the function ---- */

void flow_warn(Context *c, uint32_t s, uint32_t body, uint32_t rbrace,
               uint32_t first_label, bool returns_value)
{
    bool is_noreturn = c->syms[s].flags & AstSymbolFlagNoreturn;
    const Node *x = node_at(c, body);
    bool ends = is_noreturn || returns_value;
    /* (most end so: nothing to look for) */
    if (ends && x->c && !is_noreturn &&
        node_at(c, c->lists[x->b + x->c - 1])->op == AstNodeKind::Return)
        ends = false;
    bool variables = (c->uv_any & 14) && (c->nuv || (c->uv_any & 2)) &&
                     uninitialized_is_wanted(c);
    if (!ends && !variables)
        return;
    FlowGraph graph;
    BodyFlow flow(c, graph, first_label);
    flow.variables = variables;
    for (auto entry : common::vspan(c->uv.data(), c->nuv))
        flow.watch(entry);
    flow.statement(body);
    flow.finish();
    if (flow.refused)
        return;
    frontend::FlowEnd end = frontend::FlowEnd::Never;
    if (ends)
        end = frontend::flow_end(graph);
    if (end != frontend::FlowEnd::Never && is_noreturn)
        report_warning(c, "invalid-noreturn", true, {}, rbrace, {}, {},
                       "function declared 'noreturn' should not return");
    else if (end != frontend::FlowEnd::Never)
        return_type_warn(c, s, body, rbrace, first_label, end);
    if (variables) {
        UninitializedReport report(c, s);
        frontend::flow_uninitialized(graph, report);
    }
}

} // namespace cc

} // extern "C++"
