/*
 * statements.cpp: C's statements as VIR (doc/PLAN-c-lowering.md).
 */
#include <algorithm>
#include <optional>
#include <stdint.h>

#include "lowering.h"

namespace cc::lower
{

using Kind = AstNodeKind;

Label Lowering::label(LabelId l)
{
    const auto at = static_cast<uint32_t>(l);
    if (labels.empty())
        first_label = at;
    /* (a label whose address a static variable has is numbered where that is) */
    if (at < first_label) {
        const uint32_t before = first_label - at;
        const uint32_t count = labels.size();
        for (uint32_t i = 0; i < before; i++)
            labels.push_back({});
        for (uint32_t i = count; i--;)
            labels[i + before] = labels[i];
        for (uint32_t i = 0; i < before; i++)
            labels[i] = {};
        first_label = at;
    }
    while (labels.size() <= at - first_label)
        labels.push_back({});
    Label &made = labels[at - first_label].at;
    if (!made.id)
        made = b->label();
    return made;
}

/* whether s can be come to other than from above: a label or a case of a switch around it is in it */
bool Lowering::is_entered(Tree s) const
{
    if (!s)
        return false;
    switch (s.kind()) {
    case Kind::Label:
    case Kind::Case:
    case Kind::Default:
        return true;
    case Kind::Block: {
        const TreeList statements = as<BlockTree>(s).statements();
        for (uint32_t i = 0; i < statements.size(); i++)
            if (is_entered(statements[i]))
                return true;
        return false;
    }
    case Kind::If:
        return is_entered(as<IfTree>(s).yes()) ||
               is_entered(as<IfTree>(s).no());
    case Kind::While:
    case Kind::Do:
    case Kind::Switch:
        return is_entered(as<ConditionBodyTree>(s).body());
    case Kind::For:
        return is_entered(as<ForTree>(s).body());
    /* (a label in a statement expression is reached from in it alone) */
    default:
        return false;
    }
}

void Lowering::statement(Tree s)
{
    if (is_declined() || !s)
        return;
    if (b->is_terminated() && !is_entered(s))
        return;
    location = s.location();
    b->location(location);
    /* a statement's temporaries share their places with the next one's; a block's variables with the next block's */
    const uint64_t open = block_bytes;
    const uint32_t described = in_scope.size();
    switch (s.kind()) {
    case Kind::None:
        break;
    case Kind::Block: {
        const TreeList statements = as<BlockTree>(s).statements();
        const uint32_t outer = innermost;
        for (uint32_t i = 0; i < statements.size() && !is_declined(); i++)
            statement(statements[i]);
        if (!is_declined())
            close_scopes(outer);
        break;
    }
    case Kind::Expression:
        if (const Tree e = as<ValueTree>(s).value())
            discard(e);
        break;
    case Kind::Declaration:
        declaration(as<DeclarationTree>(s));
        return;
    case Kind::If:
        if_statement(as<IfTree>(s));
        break;
    case Kind::While:
        while_statement(as<ConditionBodyTree>(s));
        break;
    case Kind::Do:
        do_statement(as<ConditionBodyTree>(s));
        break;
    case Kind::For:
        for_statement(as<ForTree>(s));
        break;
    case Kind::Switch:
        switch_statement(as<ConditionBodyTree>(s));
        break;
    case Kind::Case:
    case Kind::Default:
        place_case(s);
        /* (what it labels may be a declaration, whose variable is the block's) */
        statement(as<LabelledTree>(s).statement());
        return;
    case Kind::Label: {
        const LabelId named = as<LabelledTree>(s).label();
        const Label at = label(named);
        if (is_declined())
            return;
        const auto number = static_cast<uint32_t>(named);
        if (unit->labels[number].addr_taken)
            b->named_label(at, codegen::gen::label_reference(number));
        labels[number - first_label].scope = innermost;
        b->place(at);
        statement(as<LabelledTree>(s).statement());
        return;
    }
    case Kind::Goto: {
        const Label to = jump_target(as<GotoTree>(s).label());
        if (!is_declined())
            b->branch(to);
        break;
    }
    case Kind::GotoIndirect: {
        const Value to = value(as<ValueTree>(s).value());
        if (!is_declined())
            b->indirect_branch(to);
        break;
    }
    case Kind::Break:
        jump(leave, leave_scope);
        break;
    case Kind::Continue:
        jump(next, next_scope);
        break;
    case Kind::Return:
        return_statement(as<ValueTree>(s));
        break;
    case Kind::Asm:
        assembly_statement(as<AssemblyTree>(s));
        break;
    default:
        decline("this statement");
        break;
    }
    if (!b->is_terminated())
        for (uint32_t i = described; i < in_scope.size(); i++)
            b->describe_end(static_cast<uint32_t>(in_scope[i]));
    in_scope.resize(described);
    block_bytes = open;
}

void Lowering::declaration(DeclarationTree d)
{
    const SymbolId s = d.symbol();
    const Sym &y = symbol(s);
    if (!d.has_lengths_from_initializer())
        capture_lengths(y.ty);
    if (!is_local(s) || is_declined())
        return;
    const bool has_cleanup = y.attrs && unit->attr[y.attrs].cleanup;
    if (has_cleanup && unit->attr[y.attrs].catch_count) {
        decline("a catch scope");
        return;
    }
    const Ctype &type = type_of(y.ty);
    if (is_variable_array(y.ty)) {
        variable_array(s, static_cast<bool>(d.initializer()));
        if (has_cleanup && !is_declined())
            open_scope({.variable = s});
        return;
    }
    if ((!scalar_of(y.ty) && !is_object(y.ty) &&
         type.kind != AstTypeKind::Array)) {
        decline("a variable of this type");
        return;
    }
    const uint32_t align = object_alignment(s);
    Value home;
    if (const uint32_t at = static_cast<uint32_t>(s) - first_symbol;
        at < slots.size())
        home = slots[at];
    if (!home.id) {
        home = slot(type.size, align, slot_holds(y.ty));
        place_local(s, home);
    }
    if (is_declined())
        return;
    Place to = pointed_to(home, y.ty);
    to.align = align;
    /* -ftrivial-auto-var-init=zero */
    if (!d.initializer() && unit->o->autozero && type.size &&
        !(y.sc == AstStorageClass::Register && y.attrs &&
          unit->attr[y.attrs].asmname)) {
        if (const auto s_of = scalar_of(y.ty); s_of && !is_atomic(y.ty))
            b->store(to, integer(0, *s_of));
        else
            b->fill(home, align, 0, type.size);
    }
    if (d.initializer())
        initialize(d.initializer(), y.ty, to);
    if (has_cleanup && !is_declined())
        open_scope({.variable = s});
}

void Lowering::if_statement(IfTree s)
{
    if (const auto known = constant(s.condition())) {
        const Tree left_out = *known != 0 ? s.no() : s.yes();
        if (!is_entered(left_out)) {
            statement(*known != 0 ? s.yes() : s.no());
            return;
        }
    }
    const Label yes = b->label(), done = b->label();
    Label no = done;
    if (s.no())
        no = b->label();
    branch(s.condition(), yes, no, yes);
    if (is_declined())
        return;
    b->place(yes);
    statement(s.yes());
    if (is_declined())
        return;
    b->branch(done);
    if (s.no()) {
        b->place(no);
        statement(s.no());
        if (is_declined())
            return;
        b->branch(done);
    }
    b->place(done);
}

/* the jump back to a loop's head.  C11 6.8.5p6: one whose controlling expression is not constant "may be assumed
   by the implementation to terminate" */
/* C11 6.8.5p6: a loop whose condition is no constant may be taken to end */
bool Lowering::ends(Tree condition) const
{
    return unit->o->finite_loops && condition && !constant(condition);
}

void Lowering::loop_back(Label to, Tree condition)
{
    if (ends(condition))
        b->branch_back(to);
    else
        b->branch(to);
}

void Lowering::loop_body(Tree body, Label to_leave, Label to_next)
{
    const Label outer_leave = leave, outer_next = next;
    const uint32_t outer_leave_scope = leave_scope,
                   outer_next_scope = next_scope;
    /* (a switch leaves `continue` to the loop around it) */
    if (to_next.id != next.id)
        next_scope = innermost;
    leave_scope = innermost;
    leave = to_leave;
    next = to_next;
    statement(body);
    leave = outer_leave;
    next = outer_next;
    leave_scope = outer_leave_scope;
    next_scope = outer_next_scope;
}

void Lowering::while_statement(ConditionBodyTree s)
{
    const Label test = b->label(), body = b->label(), done = b->label();
    b->branch(test);
    b->place(test);
    branch(s.condition(), body, done, body);
    if (is_declined())
        return;
    b->place(body);
    loop_body(s.body(), done, test);
    if (is_declined())
        return;
    loop_back(test, s.condition());
    b->place(done);
}

void Lowering::do_statement(ConditionBodyTree s)
{
    const Label body = b->label(), test = b->label(), done = b->label();
    b->branch(body);
    b->place(body);
    loop_body(s.body(), done, test);
    if (is_declined())
        return;
    b->branch(test);
    b->place(test);
    if (ends(s.condition())) {
        /* (a block of its own says that the loop ends) */
        const Label back = b->label();
        branch(s.condition(), back, done, back);
        if (is_declined())
            return;
        b->place(back);
        b->branch_back(body);
    } else {
        branch(s.condition(), body, done, done);
    }
    if (is_declined())
        return;
    b->place(done);
}

void Lowering::for_statement(ForTree s)
{
    const Label test = b->label(), body = b->label(), step = b->label(),
                done = b->label();
    const uint32_t outer = innermost;
    if (const Tree first = s.initialization()) {
        /* (its variables are the loop's) */
        if (first.kind() == Kind::Block) {
            const TreeList declared = as<BlockTree>(first).statements();
            for (uint32_t i = 0; i < declared.size() && !is_declined(); i++)
                statement(declared[i]);
        } else if (first.kind() >= Kind::Block) {
            statement(first);
        } else {
            discard(first);
        }
    }
    if (is_declined())
        return;
    b->branch(test);
    b->place(test);
    if (s.condition())
        branch(s.condition(), body, done, body);
    else
        b->branch(body);
    if (is_declined())
        return;
    b->place(body);
    loop_body(s.body(), done, step);
    if (is_declined())
        return;
    b->branch(step);
    b->place(step);
    if (const Tree e = s.step()) {
        if (e.kind() >= Kind::Block)
            statement(e);
        else
            discard(e);
    }
    if (is_declined())
        return;
    loop_back(test, s.condition());
    b->place(done);
    close_scopes(outer);
}

/* goes to `at` where the selector is in the case's range */
void Lowering::wide_case(CaseTree c, Label at, const Selector &selector)
{
    if (c.low() > c.high())
        return;
    const auto is = [&](codegen::gen::Compare how, I128 limit) {
        const Number n = selector.type;
        const Value made = wide_slot(n);
        big().store_constant(made, common::BigInteger::of(limit, true),
                             words_of(made, n).count);
        return big().compare(how, words_of(selector.value, n),
                             words_of(made, n));
    };
    const Label otherwise = b->label();
    if (c.low() == c.high()) {
        b->branch_if(is(codegen::gen::Compare::Eq, c.low()), at, otherwise);
    } else {
        const Label above = b->label();
        b->branch_if(is(codegen::gen::Compare::Ge, c.low()), above, otherwise);
        b->place(above);
        b->branch_if(is(codegen::gen::Compare::Le, c.high()), at, otherwise);
    }
    b->place(otherwise);
}

void Lowering::collect_cases(Tree s, const Selector &selector)
{
    if (!s || is_declined())
        return;
    switch (s.kind()) {
    case Kind::Case: {
        const auto c = as<CaseTree>(s);
        const Label at = b->label();
        cases.push_back({.tree = s.number(), .at = at});
        if (selector.type.is_wide()) {
            wide_case(c, at, selector);
            collect_cases(c.statement(), selector);
            return;
        }
        const uint64_t mask =
            codegen::gen::scalar_size(selector.type.scalar) == 8 ? UINT64_MAX
                                                                 : UINT32_MAX;
        uint64_t low = static_cast<uint64_t>(c.low()) & mask;
        const uint64_t high = static_cast<uint64_t>(c.high()) & mask;
        if (c.low() <= c.high()) {
            /* (an arm's values are unsigned: a range over zero is two) */
            if (low > high) {
                arms.push_back({.lo = low, .hi = mask, .target = at});
                low = 0;
            }
            arms.push_back({.lo = low, .hi = high, .target = at});
        }
        collect_cases(c.statement(), selector);
        return;
    }
    case Kind::Default: {
        fallback = b->label();
        cases.push_back({.tree = s.number(), .at = fallback});
        collect_cases(as<LabelledTree>(s).statement(), selector);
        return;
    }
    case Kind::Label:
        collect_cases(as<LabelledTree>(s).statement(), selector);
        return;
    case Kind::Block: {
        const TreeList statements = as<BlockTree>(s).statements();
        for (uint32_t i = 0; i < statements.size(); i++)
            collect_cases(statements[i], selector);
        return;
    }
    case Kind::If:
        collect_cases(as<IfTree>(s).yes(), selector);
        collect_cases(as<IfTree>(s).no(), selector);
        return;
    case Kind::While:
    case Kind::Do:
        collect_cases(as<ConditionBodyTree>(s).body(), selector);
        return;
    case Kind::For:
        collect_cases(as<ForTree>(s).body(), selector);
        return;
    default:
        return;
    }
}

void Lowering::place_case(Tree s)
{
    for (uint32_t i = first_case; i < cases.size(); i++)
        if (cases[i].tree == s.number()) {
            /* (they come in the order they were collected) */
            first_case = i + 1;
            b->place(cases[i].at);
            return;
        }
    decline("a case that its switch does not see");
}

void Lowering::switch_statement(ConditionBodyTree s)
{
    const auto type = number_of(s.condition().type());
    if (!type)
        decline("a switch on a value of this type");
    const auto known = constant(s.condition());
    Value v;
    if (!known)
        v = value(s.condition());
    if (is_declined())
        return;
    const Label done = b->label();
    const uint32_t outer_case = first_case, outer_count = cases.size();
    const Label outer_fallback = fallback;
    fallback = done;
    arms.clear();
    first_case = outer_count;
    collect_cases(s.body(), {.type = *type, .value = v});
    if (is_declined())
        return;
    std::sort(arms.begin(), arms.end(),
              [](const codegen::gen::SwitchArm &x,
                 const codegen::gen::SwitchArm &y) { return x.lo < y.lo; });
    if (known) {
        auto at = static_cast<uint64_t>(*known);
        if (codegen::gen::scalar_size(type->scalar) < 8)
            at &= UINT32_MAX;
        Label chosen = fallback;
        for (const auto &arm : arms)
            if (arm.lo <= at && at <= arm.hi)
                chosen = arm.target;
        b->branch(chosen);
    } else if (type->is_wide()) {
        b->branch(fallback);
    } else {
        b->switch_on(v, fallback, arms.data(), arms.size());
    }
    loop_body(s.body(), done, next);
    if (is_declined())
        return;
    b->branch(done);
    b->place(done);
    cases.resize(outer_count);
    first_case = outer_case;
    fallback = outer_fallback;
}

} // namespace cc::lower
