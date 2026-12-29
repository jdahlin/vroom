/*
 * statements.cpp: the control flow of statements in the lowering
 * (doc/PLAN-sema2.md, "Lowering"): scopes and what leaves them, labels and
 * gotos ([stmt.label], [stmt.goto]), loops ([stmt.iter]) and switches
 * ([stmt.switch]).
 */
module;

#include <algorithm>
#include <ranges>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include "common/fail.h"

module cplusplus;

import :internal;
import :lower;
import :context;

extern "C++" {

namespace cplusplus::sema2
{

using codegen::gen::FunctionBuilder;
using codegen::gen::Scalar;
using codegen::gen::SwitchArm;
using codegen::gen::Value;

/* the objects from `first` to `last` destroyed, the last made first, but the
   function's result when it is returned (`result_made`); of a coroutine
   destroyed where it is `suspended`, the parts of an object, too */
void Lowering::destroy_live(uint32_t first, uint32_t last, FunctionBuilder &b,
                            bool result_made, bool suspended)
{
    Restore<Optional<uint32_t>> depth(unwinding_depth);
    for (uint32_t i = last; i > first; i--) {
        /* (a copy: lowering a cleanup may append) */
        LiveObject object = live[i - 1];
        if ((object.unwinding_only && !(suspended && object.is_made())) ||
            (result_made && object.is_result))
            continue;
        /* (one that throws unwinds through those around it) */
        unwinding_depth = i - 1;
        clean_up(object, b);
    }
}

/* [stmt.jump]/2: "On exit from a scope (however accomplished), objects with
   automatic storage duration ... that have been constructed in that scope
   are destroyed in the reverse order of their construction."  The scope of
   the objects made since `mark` ends: so does it for the jumps out of it,
   which destroy them on a path of their own, one for each target */
void Lowering::end_scope(uint32_t mark, FunctionBuilder &b)
{
    if (!b.is_terminated())
        destroy_live(mark, live.size(), b);
    leave_by_gotos(mark, b);
    live.resize(mark);
}

/* ... the paths of those jumps */
void Lowering::leave_by_gotos(uint32_t mark, FunctionBuilder &b)
{
    using codegen::gen::Label;
    /* (each jump's mark is at most the live objects', so they are in the
       order of their marks) */
    if (!pending_gotos.empty() &&
        pending_gotos[pending_gotos.size() - 1].mark > mark) {
        Label rest = b.label();
        bool reached = !b.is_terminated();
        if (reached)
            b.branch(rest);
        uint32_t kept = pending_gotos.size();
        for (uint32_t i = pending_gotos.size(); i-- > 0;) {
            PendingGoto jump = pending_gotos[i];
            if (jump.mark <= mark)
                break;
            b.place(jump.at);
            /* what one that goes there has not made is destroyed first, then
               they are one */
            Optional<PendingGoto> joined;
            for (uint32_t k = i; k-- > 0 && !joined;)
                if (pending_gotos[k].mark > mark &&
                    jump.has_target_of(pending_gotos[k]))
                    joined = pending_gotos[k];
                else if (pending_gotos[k].mark <= mark)
                    break;
            uint32_t down_to = std::max(mark, jump.stop);
            if (joined)
                down_to = joined->mark;
            destroy_live(down_to, jump.mark, b, jump.returns_elided);
            if (joined) {
                b.branch(joined->at);
                continue;
            }
            if (jump.out && down_to == jump.stop) {
                b.branch(*jump.out);
                continue;
            }
            jump.at = b.label();
            jump.mark = mark;
            b.branch(jump.at);
            pending_gotos[--kept] = jump;
        }
        /* (the kept ones, from the end, move down over the others) */
        uint32_t at = 0;
        while (at < pending_gotos.size() && pending_gotos[at].mark <= mark &&
               at < kept)
            at++;
        for (uint32_t i = kept; i < pending_gotos.size(); i++)
            pending_gotos[at++] = pending_gotos[i];
        pending_gotos.resize(at);
        if (reached)
            b.place(rest);
    }
}

/* (a function's body is lowered once for each of its symbols, its labels
   new each time) */
Lowering::LoweredLabel &Lowering::lowered_label(Label label)
{
    labels.resize_zeroed(context.next_label());
    LoweredLabel &entry = labels[label.index()];
    if (entry.function != function_serial)
        entry = {.function = function_serial};
    return entry;
}

/* [ext:gnu_labels_as_values]: the symbol of `label`'s address, of this
   copy of the function */
Symbol Lowering::label_symbol(Label label, Location at)
{
    /* (the two symbols of a constructor or destructor are two copies here:
       a static table would lead from one into the other) */
    if (lowered && lowered->is_constructor())
        refuse(at, "ext:gnu_labels_as_values",
               "lowering a label's address in a constructor");
    if (lowered && lowered->name().is_destructor())
        refuse(at, "ext:gnu_labels_as_values",
               "lowering a label's address in a destructor");
    return back_end.label_address(label_number(label));
}

/* the code generator's label for it, of this copy of the function */
uint32_t Lowering::label_number(Label label)
{
    LoweredLabel &entry = lowered_label(label);
    if (!entry.number) {
        size_t length = 0;
        const char *name = context.spelling(label.name(), &length);
        entry.number = back_end.label(name, length);
    }
    return *entry.number;
}

/* [ext:gnu_statement_expressions]: the statements, then the last one's
   value (of class type: the object `into`), and what the block made
   destroyed after it */
Value Lowering::statement_expression(Expression e, FunctionBuilder &b,
                                     Optional<Value> into)
{
    uint32_t mark = live.size();
    DebugBlock block(debug);
    Restore<bool> inside(in_statement_expression, true);
    Value result{};
    Optional<Statement> last;
    for (Statement s : e.body().statements()) {
        if (last)
            statement(*last, b);
        last = s;
    }
    if (last && !e.type().is_void())
        debug.place(last->where(), b);
    if (last && e.type().is_void())
        statement(*last, b);
    else if (last && into)
        initialize_object(*last->operand(), *into, false, b);
    else if (last)
        result = expression(*last->operand(), b);
    end_scope(mark, b);
    return result;
}

/* [stmt.label]: the gotos before it that are still to reach it do; those
   after it go to its own block */
void Lowering::place_label(Label label, FunctionBuilder &b)
{
    LoweredLabel &entry = lowered_label(label);
    entry.at = b.label();
    entry.mark = live.size();
    entry.placed = true;
    uint32_t kept = 0;
    for (PendingGoto jump : pending_gotos) {
        if (!jump.to || !(*jump.to == label)) {
            pending_gotos[kept++] = jump;
            continue;
        }
        /* ([stmt.dcl]/3: no jump passes an object with a destructor) */
        if (jump.mark != live.size())
            refuse(label.where(), "stmt.dcl",
                   "a label past an object with a destructor");
        b.place(jump.at);
    }
    pending_gotos.resize(kept);
    b.place(entry.at);
    /* (its address may be taken before or after here, or by a table) */
    if (label.address_taken())
        b.named_label(entry.at, label_symbol(label, label.where()).reference());
}

/* [stmt.goto]; [stmt.jump]/2: "Transfer out of a loop, out of a block, or
   back past an initialized variable with automatic storage duration
   involves the destruction of objects with automatic storage duration that
   are in scope at the point transferred from but not at the point
   transferred to." */
void Lowering::goto_label(Label label, FunctionBuilder &b)
{
    const LoweredLabel &entry = lowered_label(label);
    if (entry.placed) {
        destroy_live(entry.mark, live.size(), b);
        b.branch(entry.at);
        return;
    }
    leave_through_scopes({.to = label}, b);
}

/* a jump to what is out of scopes that end later: what they made is
   destroyed there (leave_by_gotos) */
void Lowering::leave_through_scopes(PendingGoto jump, FunctionBuilder &b)
{
    if (jump.out && !has_to_destroy(jump.stop, false)) {
        b.branch(*jump.out);
        return;
    }
    jump.at = b.label();
    jump.mark = live.size();
    pending_gotos.append(jump);
    b.branch(jump.at);
}

/* the objects made since `mark` have code to run when they are destroyed */
bool Lowering::has_to_destroy(uint32_t mark, bool result_made) const
{
    for (uint32_t i = mark; i < live.size(); i++) {
        const LiveObject &object = live[i];
        if (!object.unwinding_only && object.kind != LiveObject::Kind::Done &&
            object.kind != LiveObject::Kind::Try &&
            !(result_made && object.is_result))
            return true;
    }
    return false;
}

/* [stmt.dcl]/3: the variables of a declaration no control reaches, which a
   jump may pass when they are not initialized, and which statements behind a
   label that nothing reaches either may name: their objects alone */
void Lowering::unreached_variables(Statement s, FunctionBuilder &b)
{
    for (Variable v : s.variables()) {
        if (v.storage_duration() == StorageDuration::Static && !v.binding() &&
            back_end.is_unoptimized())
            static_local(v, b);
        if (v.storage_duration() == StorageDuration::Static || v.binding())
            continue;
        if (v.type().as_reference())
            local_slot(v, Scalar::Ptr, b);
        else if (context.layout(v.type()))
            place_local(v, temporary(v.type(), b));
    }
}

/* the value of a condition, a full-expression ([intro.execution]/5) */
Value Lowering::condition_value(Expression condition, bool only_tested,
                                FunctionBuilder &b)
{
    uint32_t mark = live.size();
    Value value;
    if (only_tested)
        value = tested(condition, b);
    else
        value = expression(condition, b);
    end_full_expression(mark, b);
    /* (one that does not return, and what follows is reached by a label) */
    if (b.is_terminated())
        return b.integer(vir::Type::I32, 0);
    return value;
}

/* whether evaluating `e` makes no temporary object, so that nothing is
   destroyed after it (false: it may) */
static bool makes_no_temporary(Expression e)
{
    if (e.is_prvalue() && e.type().as_class())
        return false;
    switch (e.kind()) {
    case ExpressionKind::Literal:
    case ExpressionKind::Name:
    case ExpressionKind::This:
    case ExpressionKind::Enumerator:
        return true;
    case ExpressionKind::LvalueToRvalue:
    case ExpressionKind::Conversion:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
    case ExpressionKind::Unary:
    case ExpressionKind::Binary:
    case ExpressionKind::Logical:
    case ExpressionKind::Assignment:
    case ExpressionKind::Member:
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
        break;
    default:
        return false;
    }
    for (uint32_t i = 0; i < e.operand_count(); i++)
        if (!makes_no_temporary(e.operand(i)))
            return false;
    return true;
}

/* [impl.clang]: each operand of a condition's && and || is branched on: no
   bool is stored and read back */
void Lowering::branch_operands(Expression condition, bool only_tested,
                               codegen::gen::Label yes, codegen::gen::Label no,
                               Optional<bool> expected, FunctionBuilder &b)
{
    if (condition.kind() == ExpressionKind::Logical && !decided(condition) &&
        !decided(condition.left()) && !decided(condition.right())) {
        codegen::gen::Label right = b.label();
        /* (a && b that holds has both; one that does not says nothing of a) */
        Optional<bool> left;
        if (expected == condition.is_logical_and())
            left = expected;
        if (condition.is_logical_and())
            branch_operands(condition.left(), true, right, no, left, b);
        else
            branch_operands(condition.left(), true, yes, right, left, b);
        b.place(right);
        branch_operands(condition.right(), only_tested, yes, no, expected, b);
        return;
    }
    Value tested = condition_value(condition, only_tested, b);
    if (expected)
        b.branch_if(tested, yes, no, *expected);
    else
        b.branch_if(tested, yes, no);
}

Optional<bool> Lowering::expected_value(Expression e)
{
    bool negated = false;
    if (back_end.is_unoptimized())
        return none_value;
    /* (what stands around the call: !, and the conversions to bool and long) */
    for (;;) {
        if (e.kind() == ExpressionKind::Conversion) {
            e = e.operand();
        } else if (e.kind() == ExpressionKind::Unary &&
                   e.unary_operator() == UnaryOperator::Not) {
            e = e.operand();
            negated = !negated;
        } else {
            break;
        }
    }
    if (e.kind() != ExpressionKind::Call ||
        e.called().builtin() != BuiltinId::Expect || e.argument_count() != 2)
        return none_value;
    auto value = constant(e.argument(1));
    if (!value)
        return none_value;
    return (*value != 0) != negated;
}

void Lowering::branch_condition(Expression condition, bool only_tested,
                                codegen::gen::Label yes, codegen::gen::Label no,
                                FunctionBuilder &b, Optional<bool> expected)
{
    if (!expected)
        expected = expected_value(condition);
    if (condition.kind() == ExpressionKind::Logical &&
        makes_no_temporary(condition)) {
        branch_operands(condition, only_tested, yes, no, expected, b);
        return;
    }
    Value tested = condition_value(condition, only_tested, b);
    if (expected)
        b.branch_if(tested, yes, no, *expected);
    else
        b.branch_if(tested, yes, no);
}

/* [impl.clang]: the program does not come here with the condition false.  It
   is evaluated to say so, which nothing can tell if it has no effect; what
   may have one is ignored, and at -O0 nobody asks. */
void Lowering::assume(Expression condition, FunctionBuilder &b)
{
    if (back_end.is_unoptimized() || b.is_terminated() ||
        !makes_no_temporary(condition))
        return;
    const OperandEffects effects = operand_effects(condition);
    if (effects.side_effects || effects.calls || effects.unknown)
        return;
    codegen::gen::Label holds = b.label();
    codegen::gen::Label fails = b.label();
    branch_condition(condition, true, holds, fails, b);
    if (failed)
        return;
    b.place(fails);
    b.unreachable();
    b.place(holds);
}

/* [stmt.while]/1, [stmt.do]/2, [stmt.for]/1: the condition tested before
   each execution of the body (after it, of a do), a for's expression
   evaluated after the body and before the next test; continue jumps to
   that test or expression, break past the loop ([stmt.cont]/1,
   [stmt.break]/1).  [stmt.while]/2: "The variable created in the condition
   is destroyed and created with each iteration of the loop." */
void Lowering::loop(Statement s, FunctionBuilder &b)
{
    using codegen::gen::Label;
    uint32_t mark = live.size();
    DebugBlock block(debug);
    if (auto init = s.init_statement())
        statement(*init, b);
    uint32_t iteration = live.size();
    Label test = b.label();
    Label body = b.label();
    Label advance = b.label();
    Label exit = b.label();
    if (s.kind() == StatementKind::Do)
        b.branch(body);
    b.place(test);
    if (auto declared = s.condition_declaration())
        statement(*declared, b);
    /* (a loop only a break ends: what follows it is reached by one alone) */
    bool ends = false;
    if (auto condition = s.loop_condition();
        condition && !constant(*condition).value_or(0)) {
        ends = true;
        debug.place(condition->where(), b);
        Label ended = exit;
        if (live.size() > iteration)
            ended = b.label();
        branch_condition(*condition, false, body, ended, b);
        if (failed)
            return;
        if (live.size() > iteration) {
            b.place(ended);
            destroy_live(iteration, live.size(), b);
            b.branch(exit);
        }
    }
    b.place(body);
    jump_targets.append({.break_to = exit,
                         .continue_to = advance,
                         .continues = true,
                         .break_mark = iteration,
                         .mark = live.size()});
    substatement(s.body(), b);
    ends = ends || jump_targets[jump_targets.size() - 1].left;
    jump_targets.resize(jump_targets.size() - 1);
    b.place(advance);
    if (auto increment = s.increment()) {
        uint32_t increment_mark = live.size();
        debug.place(increment->where(), b);
        discarded(*increment, b);
        end_full_expression(increment_mark, b);
    }
    end_scope(iteration, b);
    /* [intro.progress]/1: "The implementation may assume that any thread will eventually
       do one of the following: terminate, [...]"; [impl.clang]: not of `while (true);` */
    if (!b.is_terminated()) {
        if (ends && back_end.finite_loops())
            b.branch_back(test);
        else
            b.branch(test);
    }
    if (ends)
        b.place(exit);
    end_scope(mark, b);
}

/* [stmt.switch]/5 of the value `known`: the body from the label it matches
   on; the other labels lead nowhere */
void Lowering::decided_switch(Statement s, uint64_t known, uint32_t mark,
                              FunctionBuilder &b)
{
    using codegen::gen::Label;
    FundamentalType type = s.loop_condition()->type().representation();
    CaseMatch match{.context = context,
                    .type = type,
                    .known = context.integer_of(ConstantValue::of(known), type),
                    .matched = none_value,
                    .fallback = none_value};
    each_case(s.body(), match);
    case_taken = match.target();
    Restore<uint32_t> outer_mark(switch_mark, live.size());
    Label body = b.label();
    Label exit = b.label();
    if (case_taken)
        b.branch(body);
    else
        b.branch(exit);
    case_entry = body;
    jump_targets.append({.break_to = exit,
                         .continue_to = exit,
                         .continues = false,
                         .break_mark = live.size(),
                         .mark = live.size()});
    substatement(s.body(), b);
    bool ends = !case_taken || !b.is_terminated() ||
                jump_targets[jump_targets.size() - 1].left;
    jump_targets.resize(jump_targets.size() - 1);
    if (ends)
        b.place(exit);
    end_scope(mark, b);
}

/* [stmt.switch]/5 of a __int128: a machine switch has no operand of that
   width, so each label's range is compared in turn */
void Lowering::wide_dispatch(Value value, Type type,
                             codegen::gen::Label fallback, FunctionBuilder &b)
{
    using codegen::gen::Compare;
    using codegen::gen::Label;
    Value bound = temporary(type, b);
    for (uint32_t i = case_base; i < case_labels.size(); i++) {
        auto begins = case_labels[i].label.case_value();
        if (!begins)
            continue;
        ConstantValue ends = case_labels[i].label.case_last().value_or(*begins);
        Label next = b.label();
        Compare first = Compare::Eq;
        /* (a range is above its first and then not above its last) */
        if (!(ends == *begins))
            first = Compare::Ge;
        store_wide(
            bound, b.integer(vir::Type::I64, static_cast<int64_t>(begins->low)),
            b.integer(vir::Type::I64, static_cast<int64_t>(begins->high)),
            false, b);
        Value matched = wide_compare(first, value, bound, type, b);
        if (first == Compare::Ge) {
            Label above = b.label();
            b.branch_if(matched, above, next);
            b.place(above);
            store_wide(
                bound,
                b.integer(vir::Type::I64, static_cast<int64_t>(ends.low)),
                b.integer(vir::Type::I64, static_cast<int64_t>(ends.high)),
                false, b);
            matched = wide_compare(Compare::Le, value, bound, type, b);
        }
        b.branch_if(matched, case_labels[i].at, next);
        b.place(next);
    }
    b.branch(fallback);
}

/* [stmt.switch]/5: the condition evaluated, then a jump to the matching
   case label, else to the default label, else past the statement */
void Lowering::switch_statement(Statement s, FunctionBuilder &b)
{
    using codegen::gen::Label;
    uint32_t mark = live.size();
    DebugBlock block(debug);
    if (auto init = s.init_statement())
        statement(*init, b);
    Expression condition = *s.loop_condition();
    Optional<Scalar> scalar = scalar_of(condition.type());
    bool wide = is_wide(condition.type());
    if (wide) {
        scalar = Scalar::U64;
        if (context.is_signed(condition.type().representation()))
            scalar = Scalar::I64;
    }
    if (!scalar) {
        refuse(condition.where(), "stmt.switch", "a condition of this type");
        return;
    }
    /* [impl.clang]: a constant condition is not evaluated, nor are the
       statements only another label leads to made */
    Restore<bool> outer_decided(case_decided, false);
    Restore<Optional<Statement>> outer_taken(case_taken, none_value);
    /* (a __int128's labels may differ in the word a known value lacks) */
    if (auto known = decided(condition); known && !wide) {
        case_decided = true;
        decided_switch(s, static_cast<uint64_t>(*known), mark, b);
        return;
    }
    Value value = condition_value(condition, false, b);
    if (failed)
        return;
    uint32_t bytes = codegen::gen::scalar_size(*scalar);
    bool is_signed = codegen::gen::scalar_is_signed(*scalar);
    Scalar selector_scalar = Scalar::I32;
    if (bytes == 8)
        selector_scalar = Scalar::I64;
    Value selector = value;
    if (!wide && *scalar != selector_scalar)
        selector = b.convert(value, *scalar, selector_scalar);
    uint64_t mask = ~uint64_t{0};
    if (bytes < 8)
        mask = (uint64_t{1} << 32) - 1;
    Restore<uint32_t> outer_base(case_base, case_labels.size());
    Restore<uint32_t> outer_next(case_next, case_labels.size());
    Restore<uint32_t> outer_mark(switch_mark, live.size());
    Label exit = b.label();
    Label fallback = exit;
    struct Collect {
        OwnedArray<CaseLabel> &labels;
        FunctionBuilder &b;
        Label *fallback;
        void operator()(Statement label)
        {
            Label at = b.label();
            labels.append({.label = label, .at = at});
            if (label.is_default())
                *fallback = at;
        }
    };
    Collect collect{.labels = case_labels, .b = b, .fallback = &fallback};
    each_case(s.body(), collect);
    if (wide) {
        wide_dispatch(value, condition.type(), fallback, b);
    } else {
        OwnedArray<SwitchArm> arms;
        for (uint32_t i = case_base; i < case_labels.size(); i++) {
            auto begins = case_labels[i].label.case_value();
            if (!begins)
                continue;
            uint64_t first = begins->low;
            uint64_t last =
                case_labels[i].label.case_last().value_or(*begins).low;
            Label target = case_labels[i].at;
            bool is_empty = last < first;
            if (is_signed)
                is_empty =
                    static_cast<int64_t>(last) < static_cast<int64_t>(first);
            if (is_empty)
                continue;
            /* (an arm's values are unsigned: a range over zero is two) */
            uint64_t low = first & mask;
            uint64_t high = last & mask;
            if (low > high) {
                arms.append({.lo = low, .hi = mask, .target = target});
                low = 0;
            }
            arms.append({.lo = low, .hi = high, .target = target});
        }
        std::sort(
            arms.begin(), arms.end(),
            [](const SwitchArm &x, const SwitchArm &y) { return x.lo < y.lo; });
        b.switch_on(selector, fallback, arms.begin(), arms.size());
    }
    /* (continue is the enclosing loop's: jump_out passes this one over) */
    jump_targets.append({.break_to = exit,
                         .continue_to = exit,
                         .continues = false,
                         .break_mark = live.size(),
                         .mark = live.size()});
    substatement(s.body(), b);
    jump_targets.resize(jump_targets.size() - 1);
    case_labels.resize(case_base);
    b.place(exit);
    end_scope(mark, b);
}

/* [stmt.switch]/5: "control is passed to the statement following the
   matched case label" */
void Lowering::case_label(Statement s, FunctionBuilder &b)
{
    /* (a decided switch's: control comes here from the statement before,
       and to the label taken from the switch) */
    if (case_decided) {
        if (case_taken == s && live.size() != switch_mark)
            refuse(s.where(), "stmt.dcl",
                   "a case label past an object with a destructor");
        if (case_taken == s)
            b.place(case_entry);
        statement(s.labeled(), b);
        return;
    }
    /* (a jump past the declaration of an object with a destructor would
       destroy one never made: [stmt.dcl]/3 allows it of none) */
    if (live.size() != switch_mark)
        refuse(s.where(), "stmt.dcl",
               "a case label past an object with a destructor");
    /* (each_case collected the labels in the order they are lowered in) */
    if (case_next >= case_labels.size() || !(case_labels[case_next].label == s))
        VBUG("a case label out of its switch's order");
    b.place(case_labels[case_next].at);
    case_next++;
    statement(s.labeled(), b);
}

/* [stmt.jump]/2: on exit from the loop's or switch's scopes, their live
   objects are destroyed; then the jump */
void Lowering::jump_out(bool is_break, FunctionBuilder &b)
{
    for (JumpTarget &target : std::views::reverse(jump_targets)) {
        if (!is_break && !target.continues)
            continue;
        if (is_break) {
            target.left = true;
            leave_through_scopes(
                {.out = target.break_to, .stop = target.break_mark}, b);
        } else {
            leave_through_scopes(
                {.out = target.continue_to, .stop = target.mark}, b);
        }
        return;
    }
}

/* [stmt.select]/2: "The substatement in a selection-statement (each
   substatement, in the else form of the if statement) implicitly defines
   a block scope": its objects end with it */
void Lowering::substatement(Statement s, FunctionBuilder &b)
{
    uint32_t mark = live.size();
    statement(s, b);
    end_scope(mark, b);
}

} // namespace cplusplus::sema2

} // extern "C++"
