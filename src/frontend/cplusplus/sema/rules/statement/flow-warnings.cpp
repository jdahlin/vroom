/*
 * flow-warnings.cpp: see flow-warnings.h.  The walk says what clang's CFG of
 * the body holds; frontend/flow.h answers from it, for C and C++ alike.
 */
module;

#include <algorithm>
#include <array>
#include <type_traits>
#include <utility>
#include <stdint.h>
#include <stddef.h>

#include "frontend/flow.h"

module cplusplus;

import :internal;
import :context;
import :model;
import :rules_statement;
import :rules_template;

extern "C++" {

namespace cplusplus::sema
{

using frontend::FlowBlock;
using frontend::FlowBranch;
using frontend::FlowBuilder;
using frontend::FlowEvent;
using frontend::FlowGraph;
using frontend::FlowKnown;
using frontend::FlowOrigin;
using frontend::FlowStep;
using frontend::FlowUse;

namespace
{

/* where `e` begins: its leftmost operand */
Location first_token(Expression e)
{
    Location first = e.where();
    for (;;) {
        switch (e.kind()) {
        case ExpressionKind::LvalueToRvalue:
        case ExpressionKind::Conversion:
        case ExpressionKind::Materialize:
        case ExpressionKind::PostIncrement:
            e = e.operand();
            break;
        case ExpressionKind::Binary:
        case ExpressionKind::Logical:
        case ExpressionKind::Comma:
        case ExpressionKind::VectorElement:
            e = e.left();
            break;
        case ExpressionKind::Assignment:
            e = e.assigned_object();
            break;
        case ExpressionKind::Conditional:
            e = e.condition();
            break;
        case ExpressionKind::Member:
            e = e.object();
            break;
        case ExpressionKind::MemberCall:
            e = e.object_pointer();
            break;
        default:
            return first;
        }
        if (SourceReader::precedes(e.where(), first))
            first = e.where();
    }
}

/* whether `e` may be a constant, without evaluating it: most conditions are
   not, and are not tried */
bool may_be_constant(Expression e)
{
    switch (e.kind()) {
    case ExpressionKind::Literal:
    case ExpressionKind::Enumerator:
    case ExpressionKind::Constant:
    case ExpressionKind::TypeTrait:
    case ExpressionKind::SizeOf:
    case ExpressionKind::Noexcept:
        return true;
    case ExpressionKind::LvalueToRvalue: {
        if (e.operand().kind() != ExpressionKind::Name)
            return false;
        auto variable = e.operand().named().as_variable();
        return variable && variable->is_potentially_constant();
    }
    case ExpressionKind::Conversion:
    case ExpressionKind::Unary:
        return may_be_constant(e.operand());
    /* (one side may decide) */
    case ExpressionKind::Logical:
        return may_be_constant(e.left()) || may_be_constant(e.right());
    case ExpressionKind::Binary:
        return may_be_constant(e.left()) && may_be_constant(e.right());
    case ExpressionKind::Call:
        if (e.called().constexpr_kind() == ConstexprKind::None)
            return false;
        for (Expression argument : e.arguments())
            if (!may_be_constant(argument))
                return false;
        return true;
    default:
        return false;
    }
}

bool destroying_stops(Type type);

/* whether destroying an object of `c` does not return: clang's
   isAnyDestructorNoReturn */
bool destroying_stops(Class c)
{
    if (!c.has_nontrivial_destructor())
        return false;
    if (auto destructor = c.destructor();
        destructor && destructor->is_noreturn())
        return true;
    for (BaseClass base : c.bases())
        if (destroying_stops(base.base))
            return true;
    for (Declaration d : c.members().members_after(none_value))
        if (auto member = d.as_data_member(); member &&
                                              !member->is_anonymous_union() &&
                                              destroying_stops(member->type()))
            return true;
    return false;
}

bool destroying_stops(Type type)
{
    auto c = type.element_type().as_class();
    return c && type.is_complete() && destroying_stops(*c);
}

/* whether control plainly does not pass `s`, which needs no graph: most
   functions end so */
bool plainly_leaves(Statement s)
{
    for (;;) {
        switch (s.kind()) {
        case StatementKind::Return:
            return true;
        case StatementKind::Compound: {
            Optional<Statement> last;
            for (Statement inner : s.statements())
                last = inner;
            if (!last)
                return false;
            s = *last;
            break;
        }
        case StatementKind::If: {
            auto otherwise = s.else_statement();
            if (!otherwise || !plainly_leaves(s.then_statement()))
                return false;
            s = *otherwise;
            break;
        }
        default:
            return false;
        }
    }
}

/* a variable whose value is followed: clang's isTrackedVar */
bool is_followed(Variable v)
{
    Type type = v.type();
    return (type.is_scalar() || type.as_vector()) &&
           v.storage_duration() == StorageDuration::Automatic && !v.binding();
}

/* whether a variable may be read before it has a value: most bodies have
   none, and are not walked */
class FindUnset
{
  public:
    /* declared without a value, and then not assigned first, or perhaps
       passed by a jump */
    bool unset = false, doubtful = false, has_label = false;

    void operator()(Statement s)
    {
        switch (s.kind()) {
        case StatementKind::Return:
        case StatementKind::Expression:
            return;
        case StatementKind::Declaration:
            declared(s, false);
            return;
        case StatementKind::Label:
            has_label = true;
            break;
        case StatementKind::Switch:
            if (s.body().kind() == StatementKind::Compound)
                for (Statement inner : s.body().statements()) {
                    while (inner.kind() == StatementKind::Case ||
                           inner.kind() == StatementKind::Label)
                        inner = inner.labeled();
                    if (inner.kind() == StatementKind::Declaration)
                        declared(inner, true);
                }
            [[fallthrough]];
        case StatementKind::If:
        case StatementKind::For:
            if (auto init = s.init_statement())
                (*this)(*init);
            break;
        default:
            break;
        }
        each_substatement(s, *this);
    }
    bool found() const
    {
        return doubtful || (unset && has_label);
    }

  private:
    void declared(Statement s, bool may_be_passed)
    {
        for (Variable v : s.variables()) {
            if (v.initializer()) {
                doubtful = doubtful || (v.names_itself() && is_followed(v));
                continue;
            }
            if (!is_followed(v))
                continue;
            unset = true;
            has_label = has_label || may_be_passed;
            doubtful = doubtful || !v.is_assigned_first();
        }
    }
};

bool is_below(uint64_t a, uint64_t b)
{
    return a < b;
}

/* the values a switch's case labels have */
struct CaseValues {
    common::Owned<common::vector<uint64_t>> values;
    bool has_range = false;

    void operator()(Statement label)
    {
        if (label.case_last())
            has_range = true;
        if (auto value = label.case_value())
            values.push_back(value->low);
    }
};

/* clang's isAllEnumCasesCovered: a switch whose cases name every enumerator
   has no way past it */
bool covers_enumeration(Statement s, Expression condition)
{
    auto e = condition.without_conversions().type().as_enumeration();
    if (!e)
        return false;
    CaseValues cases;
    each_case(s.body(), cases);
    if (cases.has_range || cases.values.empty())
        return false;
    /* (the enumerators' values are of the enumeration's type, the labels' of
       the promoted one: the low bits are the same) */
    uint64_t mask = UINT32_MAX;
    for (uint64_t value : cases.values)
        if (value > UINT32_MAX && value < ~uint64_t{UINT32_MAX >> 1})
            mask = UINT64_MAX;
    for (uint64_t &value : cases.values)
        value &= mask;
    std::sort(cases.values.begin(), cases.values.end(), is_below);
    bool any = false;
    for (Enumerator one : e->enumerators()) {
        any = true;
        if (!std::binary_search(cases.values.begin(), cases.values.end(),
                                one.value().low & mask))
            return false;
    }
    return any;
}

/* a statement or expression the graph names */
struct FlowPlace {
    Location at;
    bool is_default = false;
};

/* ---- the body as a graph ---- */

/* what a glvalue is named for: clang takes a variable that is not read for
   one that is given a value (its address, a reference to it) */
enum class Mention : uint8_t { Other, Read, Ignored };

class BodyFlow
{
  public:
    BodyFlow(Context &context, Function function, FlowGraph &graph)
        : context(context), function(function), flow(graph)
    {
    }
    /* whether variables are followed */
    bool variables = false;
    /* FindUnset::has_label */
    bool has_label = false;
    /* a call of a function that always throws ends its path, as one of a
       noreturn function does */
    bool throwing_stops = false;
    bool has_call = false;
    /* too deep for the stack: no answer */
    bool refused = false;
    common::Owned<common::vector<FlowPlace>> places;
    common::Owned<common::vector<Variable>> watched;

    void statement(Statement s);
    void finish();
    /* (each_in_header, each_substatement) */
    void operator()(Statement s)
    {
        statement(s);
    }
    void add(Optional<Expression> e)
    {
        if (e)
            full_expression(*e);
    }

  private:
    void full_expression(Expression e);
    void expression(Expression e, Mention how = Mention::Other);
    void name(Expression e, Mention how);
    void mention(Variable v, FlowEvent::Kind kind, Location at);
    void call(Expression e);
    void argument(Expression e, Type parameter, bool does_nothing);
    template <class Parameters>
    void arguments(Expression call, Parameters parameters, bool does_nothing);
    bool returns_twice(Function called) const;
    void conditional(Expression e, Mention how);
    void condition(Expression e, uint32_t yes, uint32_t no, FlowBranch kind);
    void logical(Expression e, uint32_t yes, uint32_t no);
    void declared(Variable v);
    void compound(Statement s);
    void selection(Statement s);
    void loop(Statement s);
    void switched(Statement s);
    void guarded(Statement s);
    void thrown();
    void assembly(Assembly a);
    /* what was made in this part of an expression is destroyed */
    void destroy(bool outer)
    {
        if (std::exchange(stops, outer))
            flow.leave(FlowBlock::End::Stop);
    }
    FlowKnown known(Expression e) const;
    FlowOrigin place(Location at, bool is_default = false)
    {
        places.push_back({.at = at, .is_default = is_default});
        return places.size();
    }

    Context &context;
    Function function;
    FlowBuilder flow;
    /* the variable whose initializer is walked */
    Optional<Variable> initializing;
    /* a temporary is made whose destructor does not return */
    bool stops = false;
    /* the innermost switch, and its condition's value */
    FlowBuilder::Switch *in_switch{};
    Optional<ConstantValue> constant;
    /* the one block every computed goto leads to, and the labels it may */
    uint32_t dispatch = FlowBlock::none;
    /* where an exception thrown here is handled (none: in no try-block) */
    uint32_t thrown_to = FlowBlock::none;
    common::Owned<common::vector<Label>> taken;
};

void BodyFlow::mention(Variable v, FlowEvent::Kind kind, Location at)
{
    if (!variables)
        return;
    uint32_t key = v.index().hashed();
    uint32_t known = flow.watched(key);
    if (initializing && *initializing == v) {
        if (kind != FlowEvent::Kind::Use)
            return;
        kind = FlowEvent::Kind::UseInOwnInitializer;
        if (known == FlowBlock::none) {
            known = flow.watch(key);
            watched.push_back(v);
            flow.event(FlowEvent::Kind::Declare, known, 0);
        }
    }
    if (known != FlowBlock::none)
        flow.event(kind, known, place(at));
}

void BodyFlow::name(Expression e, Mention how)
{
    if (!variables || how == Mention::Ignored)
        return;
    auto v = e.named().as_variable();
    if (!v)
        return;
    mention(*v,
            how == Mention::Read ? FlowEvent::Kind::Use
                                 : FlowEvent::Kind::Initialize,
            e.where());
}

/* clang's CFG (tryEvaluateBool): a condition that is a constant */
FlowKnown BodyFlow::known(Expression e) const
{
    if (!may_be_constant(e) || e.is_value_dependent())
        return FlowKnown::No;
    Evaluator evaluator(context, EvaluationPurpose::Folding);
    EvaluationResult result = evaluator.evaluate_result(e);
    if (result.status == EvaluationStatus::Value)
        return result.value.low ? FlowKnown::True : FlowKnown::False;
    if (e.kind() != ExpressionKind::Logical)
        return FlowKnown::No;
    auto decides = FlowKnown::True;
    if (e.is_logical_and())
        decides = FlowKnown::False;
    if (known(e.left()) == decides || known(e.right()) == decides)
        return decides;
    return FlowKnown::No;
}

/* `e`, whose value chooses */
void BodyFlow::condition(Expression e, uint32_t yes, uint32_t no,
                         FlowBranch kind)
{
    bool outer = std::exchange(stops, false);
    if (e.kind() == ExpressionKind::Logical) {
        logical(e, yes, no);
        FlowKnown right = known(e.right());
        if (right == FlowKnown::No)
            right = known(e);
        destroy(outer);
        flow.branch(kind, place(first_token(e)), right, yes, no);
        return;
    }
    expression(e);
    destroy(outer);
    flow.branch(kind, place(first_token(e)), known(e), yes, no);
}

/* the operands of && and ||, up to the choice the right one makes */
void BodyFlow::logical(Expression e, uint32_t yes, uint32_t no)
{
    uint32_t right = flow.block();
    if (e.is_logical_and())
        condition(e.left(), right, no, FlowBranch::And);
    else
        condition(e.left(), yes, right, FlowBranch::Or);
    flow.enter(right);
    expression(e.right());
}

void BodyFlow::conditional(Expression e, Mention how)
{
    uint32_t yes = flow.block(), no = flow.block(), after = flow.block();
    condition(e.condition(), yes, no, FlowBranch::Conditional);
    /* (a temporary of one operand is destroyed where that was chosen) */
    bool outer = std::exchange(stops, false);
    flow.enter(yes);
    expression(e.if_true(), how);
    destroy(false);
    flow.jump(after);
    flow.enter(no);
    expression(e.if_false(), how);
    destroy(outer);
    flow.jump(after);
    flow.enter(after);
}

/* an argument a function may only read is no use of the variable it is or
   points to, and does not give it a value */
void BodyFlow::argument(Expression e, Type parameter, bool does_nothing)
{
    Expression passed = e.without_conversions();
    auto kind = FlowEvent::Kind::PassConstReference;
    auto reference = parameter.as_reference();
    bool is_const = reference && reference->referred().qualifiers().const_;
    if (e.is_prvalue() && passed.kind() == ExpressionKind::AddressOf) {
        auto pointer = e.type().as_pointer();
        is_const = pointer && pointer->pointee().qualifiers().const_;
        kind = FlowEvent::Kind::PassConstPointer;
        passed = passed.operand();
    }
    if (!is_const || passed.kind() != ExpressionKind::Name) {
        expression(e);
        return;
    }
    if (auto v = passed.named().as_variable(); v && !does_nothing)
        mention(*v, kind, passed.where());
}

/* (the headers do not all declare these returns_twice) */
bool BodyFlow::returns_twice(Function called) const
{
    if (called.asks(SymbolRequest::ReturnsTwice))
        return true;
    /* OPTIMIZATION: none of the names is that of a function with a body */
    if (called.body())
        return false;
    constexpr auto names = std::to_array<const char *>(
        {"setjmp", "_setjmp", "sigsetjmp", "__sigsetjmp", "vfork"});
    for (const char *name : names)
        if (called.name() == context.name_of(name))
            return true;
    return false;
}

/* a call's arguments, each with the type of its parameter (an ellipsis's have
   none) */
template <class Parameters>
void BodyFlow::arguments(Expression call, Parameters parameters,
                         bool does_nothing)
{
    auto parameter = parameters.begin();
    for (Expression passed : call.arguments()) {
        if (parameter == parameters.end()) {
            expression(passed);
            continue;
        }
        if constexpr (std::is_same_v<Parameters, ParameterList>)
            argument(passed, (*parameter).type, does_nothing);
        else
            argument(passed, *parameter, does_nothing);
        ++parameter;
    }
}

/* [ext:gnu_attributes]: whether a pointer is a variable or member declared
   noreturn (clang: a part of its type) */
bool stops_when_called(Expression callee)
{
    Expression e = callee.without_conversions();
    while (e.kind() == ExpressionKind::LvalueToRvalue ||
           e.kind() == ExpressionKind::Indirection)
        e = e.operand().without_conversions();
    if (e.kind() == ExpressionKind::Name)
        return e.named().symbol_attributes().advice.noreturn;
    return e.kind() == ExpressionKind::Member &&
           Declaration(e.accessed_member()).symbol_attributes().advice.noreturn;
}

/* whether all that `f`, defined by now, does is to throw: clang's
   isKnownToAlwaysThrow, which asks no virtual function and no specialization
   but a member of one */
bool always_throws(Context &context, Function f)
{
    if (f.is_virtual() || f.specialization() ||
        f.explicitly() == Explicitly::Specialized)
        return false;
    auto body = f.body();
    /* (a member of a specialization: as its pattern was written) */
    if (!body)
        TemplateRules(context).analyse_waiting_origins(f);
    if (auto from = Declaration(f).instantiated_from(); !body && from)
        if (auto pattern = from->as_function())
            body = pattern->body();
    if (!body || body->kind() != StatementKind::Compound ||
        body->statements().size() != 1)
        return false;
    Statement only = *body->statements().begin();
    return only.kind() == StatementKind::Expression && only.operand() &&
           only.operand()->kind() == ExpressionKind::Throw;
}

void BodyFlow::call(Expression e)
{
    if (e.kind() == ExpressionKind::IndirectCall) {
        expression(e.callee());
        arguments(e, e.callee_type().parameter_types(), false);
        if (stops_when_called(e.callee()))
            flow.leave(FlowBlock::End::Stop);
        return;
    }
    Function called = e.called();
    bool does_nothing = false;
    if (auto body = called.body())
        does_nothing = body->kind() == StatementKind::Compound &&
                       body->statements().empty();
    if (e.kind() == ExpressionKind::MemberCall)
        expression(e.object_pointer());
    arguments(e, called.parameters(), does_nothing);
    has_call = true;
    if (called.is_noreturn() ||
        (throwing_stops && always_throws(context, called)))
        flow.leave(FlowBlock::End::Stop);
    else if (!watched.empty() && returns_twice(called))
        flow.initialize_all();
}

/* `e`, and what it made is destroyed */
void BodyFlow::full_expression(Expression e)
{
    bool outer = std::exchange(stops, false);
    expression(e);
    /* (a discarded value of a class is a temporary) */
    if (e.is_prvalue() && destroying_stops(e.type()))
        stops = true;
    destroy(outer);
}

void BodyFlow::expression(Expression e, Mention how)
{
    if (port::stack_guard_low()) [[unlikely]] {
        refused = true;
        return;
    }
    switch (e.kind()) {
    /* [expr.context]/1: unevaluated operands; an immediate invocation; the
       body of another function.  And what has no operand */
    case ExpressionKind::Literal:
    case ExpressionKind::StringLiteral:
    case ExpressionKind::Enumerator:
    case ExpressionKind::This:
    case ExpressionKind::Noexcept:
    case ExpressionKind::SizeOf:
    case ExpressionKind::TypeTrait:
    case ExpressionKind::ConstantProbe:
    case ExpressionKind::OffsetOf:
    case ExpressionKind::Constant:
    case ExpressionKind::Requires:
    case ExpressionKind::Assigned:
    case ExpressionKind::Lambda:
        return;
    case ExpressionKind::Name:
        name(e, how);
        return;
    case ExpressionKind::LvalueToRvalue:
        expression(e.operand(), Mention::Read);
        return;
    case ExpressionKind::Conversion:
        switch (e.conversion()) {
        case ConversionKind::ToVoid:
            if (e.is_explicit())
                how = Mention::Ignored;
            break;
        case ConversionKind::Identity:
        case ConversionKind::Qualification:
            /* (std::move of a scalar: a use, as clang, and what a return
               statement moves by itself is none) */
            if (e.is_moved() && !e.is_prvalue() && !e.type().as_class() &&
                !(e.where() == e.operand().where()))
                how = Mention::Read;
            break;
        default:
            how = Mention::Other;
            break;
        }
        expression(e.operand(), how);
        return;
    case ExpressionKind::Binary:
        expression(e.left());
        expression(e.right());
        return;
    case ExpressionKind::Member:
        expression(e.object());
        return;
    case ExpressionKind::Unary:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
        expression(e.operand());
        return;
    case ExpressionKind::Comma:
        expression(e.left(), Mention::Ignored);
        expression(e.right(), how);
        return;
    case ExpressionKind::Assignment: {
        Expression object = e.assigned_object();
        if (!e.compound_operator()) {
            expression(e.assigned_value());
            expression(object);
            return;
        }
        expression(e.assigned_operand());
        expression(object, Mention::Read);
        if (object.kind() == ExpressionKind::Name)
            name(object, Mention::Other);
        return;
    }
    case ExpressionKind::PostIncrement: {
        Expression object = e.operand().assigned_object();
        expression(object, Mention::Read);
        if (object.kind() == ExpressionKind::Name)
            name(object, Mention::Other);
        return;
    }
    case ExpressionKind::Logical: {
        uint32_t after = flow.block();
        bool outer = std::exchange(stops, false);
        logical(e, after, after);
        destroy(outer);
        flow.jump(after);
        flow.enter(after);
        return;
    }
    case ExpressionKind::Conditional:
        conditional(e, how);
        return;
    case ExpressionKind::StatementExpression:
        statement(e.body());
        return;
    case ExpressionKind::Throw:
        if (auto object = e.thrown())
            expression(*object);
        thrown();
        return;
    case ExpressionKind::LabelAddress:
        taken.push_back(e.label());
        return;
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::IndirectCall:
        call(e);
        return;
    /* (clang: a vector's components are read without the vector) */
    case ExpressionKind::VectorOperation:
        for (Expression operand : e.operands())
            if (e.vector_operator() == VectorOperator::Swizzle &&
                operand.kind() == ExpressionKind::LvalueToRvalue)
                expression(operand.operand());
            else
                expression(operand);
        return;
    case ExpressionKind::Construct:
        for (Expression passed : e.arguments())
            expression(passed);
        if (e.called().is_noreturn())
            flow.leave(FlowBlock::End::Stop);
        return;
    case ExpressionKind::Materialize:
        expression(e.operand());
        if (destroying_stops(e.operand().type()))
            stops = true;
        return;
    default:
        for (Expression operand : e.operands())
            expression(operand);
        return;
    }
}

/* ---- statements ---- */

void BodyFlow::declared(Variable v)
{
    auto initializer = v.initializer();
    if (v.binding())
        return;
    if (!variables || !is_followed(v)) {
        if (initializer)
            add(initializer);
        return;
    }
    uint32_t key = v.index().hashed();
    if (!initializer) {
        if (v.is_initializer_refused() || (v.is_assigned_first() && !has_label))
            return;
        uint32_t known = flow.watched(key);
        if (known == FlowBlock::none) {
            known = flow.watch(key);
            watched.push_back(v);
        }
        flow.event(FlowEvent::Kind::Declare, known, 0);
        return;
    }
    Expression value = initializer->without_conversions();
    if (value.kind() == ExpressionKind::LvalueToRvalue &&
        value.operand().kind() == ExpressionKind::Name &&
        value.operand().named() == v) {
        flow.event(FlowEvent::Kind::SelfInitialize, flow.watch(key),
                   place(value.operand().where()));
        watched.push_back(v);
        return;
    }
    Optional<Variable> outer = std::exchange(initializing, v);
    full_expression(*initializer);
    initializing = outer;
    if (uint32_t known = flow.watched(key); known != FlowBlock::none)
        flow.event(FlowEvent::Kind::Initialize, known, 0);
}

void BodyFlow::compound(Statement s)
{
    bool destroyed = false;
    for (Statement inner : s.statements()) {
        statement(inner);
        if (inner.kind() != StatementKind::Declaration)
            continue;
        for (Variable v : inner.variables())
            destroyed =
                destroyed ||
                (v.storage_duration() == StorageDuration::Automatic &&
                 !v.type().as_reference() && destroying_stops(v.type()));
    }
    if (destroyed)
        flow.leave(FlowBlock::End::Stop);
}

void BodyFlow::selection(Statement s)
{
    if (auto init = s.init_statement())
        statement(*init);
    auto otherwise = s.else_statement();
    uint32_t yes = flow.block(), after = flow.block(), no = after;
    if (otherwise)
        no = flow.block();
    /* [stmt.if]/3: a constant-evaluated context chooses, not the program */
    if (s.is_consteval_if())
        flow.branch(FlowBranch::None, 0, FlowKnown::No, yes, no);
    else
        condition(s.condition(), yes, no, FlowBranch::If);
    flow.enter(yes);
    statement(s.then_statement());
    flow.jump(after);
    if (otherwise) {
        flow.enter(no);
        statement(*otherwise);
        flow.jump(after);
    }
    flow.enter(after);
}

void BodyFlow::loop(Statement s)
{
    if (s.kind() == StatementKind::Do) {
        FlowBuilder::Loop of = flow.begin_do();
        statement(s.body());
        flow.begin_step(of);
        condition(*s.loop_condition(), of.body, of.after, FlowBranch::Do);
        flow.end_loop(of);
        return;
    }
    if (auto init = s.init_statement())
        statement(*init);
    auto step = s.increment();
    auto tested = s.loop_condition();
    FlowBuilder::Loop of = flow.begin_loop(!!step);
    auto kind = FlowBranch::While;
    if (s.kind() == StatementKind::For)
        kind = FlowBranch::For;
    /* (what a range-based for is equivalent to is all at its range) */
    if (step && tested && step->where() == tested->where())
        kind = FlowBranch::RangeFor;
    if (auto declared = s.condition_declaration())
        statement(*declared);
    if (tested)
        condition(*tested, of.body, of.after, kind);
    else
        flow.branch(kind, 0, FlowKnown::True, of.body, of.after);
    flow.begin_body(of);
    statement(s.body());
    if (step) {
        flow.begin_step(of);
        full_expression(*step);
    }
    flow.end_loop(of);
}

void BodyFlow::switched(Statement s)
{
    if (auto init = s.init_statement())
        statement(*init);
    if (auto declared = s.condition_declaration())
        statement(*declared);
    Expression tested = *s.loop_condition();
    full_expression(tested);
    Optional<ConstantValue> value;
    if (may_be_constant(tested) && !tested.is_value_dependent()) {
        Evaluator evaluator(context, EvaluationPurpose::Folding);
        EvaluationResult result = evaluator.evaluate_result(tested);
        if (result.status == EvaluationStatus::Value)
            value = result.value;
    }
    bool matched = false;
    if (value) {
        CaseValues cases;
        each_case(s.body(), cases);
        for (uint64_t one : cases.values)
            matched = matched || one == value->low;
        if (cases.has_range)
            value = none_value;
    }
    FlowBuilder::Switch of = flow.begin_switch(place(s.where()));
    FlowBuilder::Switch *outer = std::exchange(in_switch, &of);
    Optional<ConstantValue> outer_constant = std::exchange(constant, value);
    statement(s.body());
    flow.end_switch(of, (value && matched) || covers_enumeration(s, tested));
    in_switch = outer;
    constant = outer_constant;
}

/* clang's CFG: a throw written in the block leads to the handlers; that a
   call may throw counts for what can be reached, not for what has a value */
void BodyFlow::guarded(Statement s)
{
    uint32_t after = flow.block(), body = flow.block();
    uint32_t dispatch_here = flow.block();
    flow.handled_by(dispatch_here);
    flow.jump(body);
    flow.enter(body);
    uint32_t outer = std::exchange(thrown_to, dispatch_here);
    statement(s.body());
    thrown_to = outer;
    flow.jump(after);
    common::Owned<common::vector<uint32_t>> handlers;
    flow.enter(dispatch_here);
    bool catches_all = false;
    for (Statement handler : s.handlers()) {
        handlers.push_back(flow.block());
        flow.jump(handlers.back());
        catches_all = catches_all || !handler.caught_type();
    }
    if (!catches_all)
        thrown();
    uint32_t i = 0;
    for (Statement handler : s.handlers()) {
        flow.enter(handlers[i++]);
        statement(handler.body());
        flow.jump(after);
    }
    flow.enter(after);
}

/* to the handlers around it, or out of the function */
void BodyFlow::thrown()
{
    if (thrown_to == FlowBlock::none) {
        flow.leave(FlowBlock::End::Stop);
        return;
    }
    flow.jump(thrown_to);
    flow.enter(flow.block());
}

void BodyFlow::assembly(Assembly a)
{
    for (AssemblyPart part : a.parts())
        if (part.kind == AssemblyPartKind::Input && part.operand)
            expression(*part.operand, Mention::Read);
    /* (clang: a "+" operand is not a use) */
    bool jumps = false;
    for (AssemblyPart part : a.parts()) {
        if (part.kind == AssemblyPartKind::Output && part.operand)
            expression(*part.operand);
        jumps = jumps || part.label;
    }
    if (!jumps)
        return;
    uint32_t after = flow.block();
    for (AssemblyPart part : a.parts())
        if (part.label)
            flow.go_to(part.label->index().hashed(), 0);
    flow.jump(after);
    flow.enter(after);
}

void BodyFlow::statement(Statement s)
{
    if (port::stack_guard_low()) [[unlikely]] {
        refused = true;
        return;
    }
    switch (s.kind()) {
    case StatementKind::Compound:
        compound(s);
        return;
    case StatementKind::Declaration:
        for (Variable v : s.variables())
            declared(v);
        return;
    case StatementKind::Return:
        add(s.operand());
        if (function.is_noreturn())
            context.warning(s.where(), "invalid-noreturn",
                            "function '{}' declared 'noreturn' should not "
                            "return",
                            function.name());
        flow.leave(FlowBlock::End::Return);
        return;
    case StatementKind::If:
        selection(s);
        return;
    case StatementKind::While:
    case StatementKind::Do:
    case StatementKind::For:
        loop(s);
        return;
    case StatementKind::Switch:
        switched(s);
        return;
    case StatementKind::Case: {
        if (in_switch && s.is_default()) {
            flow.default_label(*in_switch, place(s.where(), true));
        } else if (in_switch) {
            auto value = s.case_value();
            Location at = s.where();
            if (auto written = s.case_expression())
                at = first_token(*written);
            flow.case_label(*in_switch, place(at),
                            !constant || !value || value->low == constant->low);
        }
        statement(s.labeled());
        return;
    }
    case StatementKind::Label:
        flow.label(s.label().index().hashed());
        statement(s.labeled());
        return;
    case StatementKind::Goto:
        flow.go_to(s.label().index().hashed(), place(s.where()));
        flow.enter(flow.block());
        return;
    case StatementKind::ComputedGoto:
        add(s.operand());
        if (dispatch == FlowBlock::none)
            dispatch = flow.block();
        flow.jump(dispatch);
        flow.enter(flow.block());
        return;
    case StatementKind::Break:
        flow.break_out(place(s.where()));
        return;
    case StatementKind::Continue:
        flow.continue_loop();
        return;
    case StatementKind::Try:
        guarded(s);
        return;
    case StatementKind::Assembly:
        assembly(s.assembly());
        return;
    default:
        each_in_header(s, *this);
        each_substatement(s, *this);
        return;
    }
}

void BodyFlow::finish()
{
    if (dispatch != FlowBlock::none) {
        uint32_t last = flow.current;
        flow.enter(dispatch);
        for (Label label : taken)
            flow.go_to(label.index().hashed(), 0);
        flow.current = last;
    }
    flow.finish();
}

/* ---- -Wuninitialized ---- */

class UninitializedReport final : public frontend::FlowClient
{
  public:
    UninitializedReport(Context &context, Function function,
                        const BodyFlow &body)
        : context(context), function(function), body(body)
    {
    }
    void used(const FlowUse &use,
              common::CheckedSpan<const FlowStep> causes) override;

  private:
    Location at(FlowOrigin origin) const
    {
        return body.places[origin - 1].at;
    }
    void sometimes(const FlowUse &use, Variable v, Location where,
                   const char *whenever) const;
    void declared(Variable v) const;

    Context &context;
    Function function;
    const BodyFlow &body;
};

void UninitializedReport::sometimes(const FlowUse &use, Variable v,
                                    Location where, const char *whenever) const
{
    context.optional_warning(where, "sometimes-uninitialized",
                             "variable '{}' is used uninitialized whenever {}",
                             v.name(), whenever);
    context.note(at(use.at), "uninitialized use occurs here");
}

/* the note: how to give it a value, or where it is */
void UninitializedReport::declared(Variable v) const
{
    if (v.type().is_enumeration() || v.type().as_vector())
        context.note(v.where(), "variable '{}' is declared here", v.name());
    else
        context.note(SourceReader::following(v.where()),
                     "initialize the variable '{}' to silence this warning",
                     v.name());
}

void UninitializedReport::used(const FlowUse &use,
                               common::CheckedSpan<const FlowStep> causes)
{
    Variable v = body.watched[0];
    for (Variable one : body.watched)
        if (one.index().hashed() == use.variable)
            v = one;
    if (use.passed == FlowUse::Passed::ConstReference) {
        context.optional_warning(at(use.at), "uninitialized-const-reference",
                                 "variable '{}' is uninitialized when passed "
                                 "as a const reference argument here",
                                 v.name());
        return;
    }
    if (use.passed == FlowUse::Passed::ConstPointer) {
        context.optional_warning(at(use.at), "uninitialized-const-pointer",
                                 "variable '{}' is uninitialized when passed "
                                 "as a const pointer argument here",
                                 v.name());
        return;
    }
    if (use.in_own_initializer && use.kind != FlowUse::Kind::Maybe) {
        context.optional_warning(at(use.at), "uninitialized",
                                 "variable '{}' is uninitialized when used "
                                 "within its own initialization",
                                 v.name());
        return;
    }
    switch (use.kind) {
    case FlowUse::Kind::Always:
        context.optional_warning(
            at(use.at), "uninitialized",
            "variable '{}' is uninitialized when used here", v.name());
        declared(v);
        return;
    case FlowUse::Kind::AfterDeclaration:
        sometimes(use, v, v.where(), "its declaration is reached");
        declared(v);
        return;
    case FlowUse::Kind::AfterCall: {
        DiagnosticText text;
        context.format(text, "function '{}' is called", function.name());
        sometimes(use, v, function.where(), text.text());
        declared(v);
        return;
    }
    case FlowUse::Kind::Sometimes: {
        bool shown = false;
        for (const FlowStep &cause : causes) {
            bool is_default =
                cause.label && body.places[cause.label - 1].is_default;
            frontend::FlowCauseText text =
                frontend::flow_cause_text(cause, is_default);
            if (!text.whenever)
                continue;
            FlowOrigin origin = cause.origin;
            if (cause.branch == FlowBranch::Switch)
                origin = cause.label;
            sometimes(use, v, at(origin), text.whenever);
            if (text.remove)
                context.note(at(origin), "{}", text.remove);
            shown = true;
        }
        if (shown)
            declared(v);
        return;
    }
    case FlowUse::Kind::Maybe:
        context.optional_warning(
            at(use.at), "conditional-uninitialized",
            "variable '{}' may be uninitialized when used here", v.name());
        declared(v);
        return;
    }
}

/* ... as written: an instance's attributes are its pattern's */
bool is_naked(Function f)
{
    while (!f.symbol_attributes().naked) {
        Optional<Declaration> from = f.instantiated_from();
        if (auto made = f.specialization(); made && !from)
            from = made->of().pattern();
        if (!from || !from->as_function() || *from == Declaration(f))
            return false;
        f = *from->as_function();
    }
    return true;
}

} // namespace

/* ---- the function ---- */

void FlowWarningRules::body(Function f, bool lambda)
{
    auto body = f.body();
    if (!body || f.is_templated() || f.is_coroutine())
        return;
    Type result = f.return_type();
    bool is_noreturn = f.is_noreturn();
    bool ends =
        is_noreturn || (!result.is_void() && !result.is_dependent() &&
                        !f.is_main() && !f.name().is_constructor() &&
                        !f.name().is_destructor() && !plainly_leaves(*body));
    bool variables = context.checks_uninitialized();
    FindUnset find;
    if (variables) {
        find(*body);
        variables = find.found();
    }
    /* (clang: none after an error) */
    if ((!ends && !variables) || context.is_trapping() || context.errors() ||
        context.in_system_header(f.where()))
        return;
    FlowGraph graph;
    BodyFlow flow(context, f, graph);
    flow.variables = variables;
    flow.has_label = find.has_label;
    flow.statement(*body);
    flow.finish();
    if (flow.refused)
        return;
    auto end = frontend::FlowEnd::Never;
    if (ends && !is_naked(f))
        end = frontend::flow_end(graph);
    /* (clang: such a call says nothing of a noreturn function's end, or of
       what is uninitialized) */
    if (end != frontend::FlowEnd::Never && !is_noreturn && flow.has_call) {
        FlowGraph shorter;
        BodyFlow again(context, f, shorter);
        again.has_label = find.has_label;
        again.throwing_stops = true;
        again.statement(*body);
        again.finish();
        end = frontend::flow_end(shorter);
    }
    Statement whole = *body;
    if (whole.kind() == StatementKind::Try)
        whole = whole.body();
    Location closing = whole.block_end();
    if (end != frontend::FlowEnd::Never && is_noreturn)
        context.warning(closing, "invalid-noreturn",
                        "function declared 'noreturn' should not return");
    else if (end == frontend::FlowEnd::Always)
        context.warning(closing, "return-type",
                        "non-void {} does not return a value",
                        lambda ? "lambda" : "function");
    else if (end == frontend::FlowEnd::Sometimes)
        context.warning(closing, "return-type",
                        "non-void {} does not return a value in all control "
                        "paths",
                        lambda ? "lambda" : "function");
    if (flow.watched.empty())
        return;
    UninitializedReport report(context, f, flow);
    frontend::flow_uninitialized(graph, report);
}

} // namespace cplusplus::sema
} // extern "C++"
