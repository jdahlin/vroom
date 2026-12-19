/* statements: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

/* what a function with an asm goto must not have */
bool Emitter::jump_allowed()
{
    /* ([stmt.dcl]/2: a jump out of an object's scope destroys it: not
       built yet) */
    for (const Cleanup &c : cleanups)
        if (!c.eh_only)
            return refuse("a label or goto with objects to destroy");
    return true;
}

/* ---- statements ---- */

/* [stmt.dcl]/2: a jump destroys what is live where it is made and not at
   its label, which is what was made after the label's last (no jump may
   enter an object's scope) */
bool Emitter::goto_statement(const SemanticNode &n)
{
    auto goto_statement_node = n.as<SemanticNode::Kind::GotoStatement>();
    NamedLabel &target =
        named_label(static_cast<uint32_t>(goto_statement_node.identifier()));
    if (b->is_terminated())
        return true;
    if (target.placed) {
        if (!leave(target.depth, false))
            return false;
        if (named_destroyed && !target.named &&
            !destroy(named_object.at, named_destructor.value(), {}))
            return false;
        b->branch(target.label);
        return true;
    }
    if (!named_destroyed &&
        std::all_of(cleanups.begin(), cleanups.end(),
                    [](const Cleanup &c) { return c.eh_only; })) {
        b->branch(target.label);
        return true;
    }
    ForwardGoto g = {.identifier = target.identifier,
                     .from = b->label(),
                     .first = goto_cleanups.size(),
                     .count = cleanups.size(),
                     .named = named_destroyed,
                     .tries = tries.size()};
    for (const Cleanup &c : cleanups)
        goto_cleanups.append(c);
    forward_gotos.append(g);
    b->branch(g.from);
    return true;
}

bool Emitter::identifier_label(const SemanticNode &n)
{
    auto identifier_label_node = n.as<SemanticNode::Kind::IdentifierLabel>();
    NamedLabel &l =
        named_label(static_cast<uint32_t>(identifier_label_node.identifier()));
    l.placed = true;
    l.named = named_destroyed;
    l.depth = cleanups.size();
    for (size_t k = goto_scope; k < forward_gotos.size(); k++) {
        const ForwardGoto g = forward_gotos[k];
        if (g.identifier != l.identifier)
            continue;
        if (!b->is_terminated())
            b->branch(l.label);
        b->place(g.from);
        /* what was live at the goto, so that one that throws unwinds what
           is below it, as at any other exit */
        OwnedArray<Cleanup> here;
        for (const Cleanup &c : cleanups)
            here.append(c);
        cleanups.resize(0);
        for (uint32_t i = 0; i < g.count; i++)
            cleanups.append(goto_cleanups[g.first + i]);
        /* (a try block left by the jump would not catch it) */
        for (uint32_t i = l.depth; r.exceptions && i < g.count; i++)
            if (g.tries > tries.size() && may_throw(cleanups[i]))
                return refuse("a destructor that may throw");
        bool left = leave(l.depth, false);
        cleanups.resize(0);
        for (const Cleanup &c : here)
            cleanups.append(c);
        if (!left)
            return false;
        if (g.named && !l.named &&
            !destroy(named_object.at, named_destructor.value(), {}))
            return false;
        b->branch(l.label);
    }
    b->place(l.label);
    /* (an inlined body's label has no address) */
    uint32_t reference = 0;
    if (inlined.empty())
        reference = r.unit.label_reference(l.identifier);
    if (reference) {
        b->named_label(l.label, reference);
        l.referenced = true;
    }
    return statement(identifier_label_node.substatement());
}

/* whether statement index is an expression statement that calls a function
   declared noreturn by name */
bool Emitter::is_noreturn_call_statement(SemanticIndex index)
{
    if (node(index).kind != SemanticNode::Kind::ExpressionStatement)
        return false;
    SemanticIndex called =
        node(index).as<SemanticNode::Kind::ExpressionStatement>().expression();
    if (node(called).kind != SemanticNode::Kind::Call)
        return false;
    SemanticIndex callee = node(called).as<SemanticNode::Kind::Call>().callee();
    if (node(callee).kind == SemanticNode::Kind::Conversion)
        callee = node(callee).as<SemanticNode::Kind::Conversion>().operand();
    return node(callee).kind == SemanticNode::Kind::Entity &&
           a.entity_table[node(callee).declared_a()].gnu_flags.has(
               GnuFlag::Noreturn);
}

bool Emitter::statement(SemanticIndex index)
{
    if (!index)
        return true;
    /* (a copy: lowering a child can fold a constant expression, which adds
       semantic nodes and moves the table) */
    const SemanticNode n = node(index);
    /* -g: a statement's code is at its line ([impl.clang]: a block has
       none of its own) */
    if (r.has_locations && !nodebug_inline &&
        n.kind != SemanticNode::Kind::Block &&
        n.kind != SemanticNode::Kind::Declarations) {
        location = r.unit.location_of(n.at);
        b->location(location);
        debug_event(::codegen::gen::DebugEvent::Position, location);
    }
    bool scoped = n.kind == SemanticNode::Kind::Block && index != debug_body;
    if (scoped)
        debug_event(::codegen::gen::DebugEvent::Enter, 0);
    switch (n.kind) {
    case SemanticNode::Kind::Block:
    case SemanticNode::Kind::Declarations: {
        auto mark = cleanups.size();
        uint64_t bytes = block_bytes;
        if (n.kind == SemanticNode::Kind::Block)
            block_depth++;
        uint32_t first = 0, count = 0;
        if (n.kind == SemanticNode::Kind::Block) {
            auto held = n.as<SemanticNode::Kind::Block>();
            first = held.statements_first();
            count = held.statements_count();
        } else {
            auto list = n.as<SemanticNode::Kind::Declarations>();
            first = list.declarations_first();
            count = list.declarations_count();
        }
        NodeList items = a.semantics.nodes(first);
        /* [impl.clang] no code after a call of a noreturn function, as
           clang's: the expression and return statements that follow it, up
           to any other statement (a label may be jumped to), are not lowered
           and what they name has no symbol */
        bool dead = false;
        for (uint32_t i = 0; i < count; i++) {
            const SemanticNode &item = node(items[i]);
            if (dead && (item.kind == SemanticNode::Kind::ExpressionStatement ||
                         item.kind == SemanticNode::Kind::ReturnStatement ||
                         item.kind == SemanticNode::Kind::NullStatement))
                continue;
            dead = false;
            if (!statement(items[i]))
                return false;
            dead = is_noreturn_call_statement(items[i]);
        }
        /* (a declarations node's variables are the enclosing block's) */
        if (n.kind == SemanticNode::Kind::Declarations)
            return true;
        if (scoped)
            debug_event(::codegen::gen::DebugEvent::Leave, 0);
        /* the block's storage is free once its cleanups have run */
        bool left = leave(mark, true);
        block_depth--;
        block_bytes = bytes;
        return left;
    }
    case SemanticNode::Kind::NullStatement:
        return true;
    case SemanticNode::Kind::ExpressionStatement: {
        auto evaluated = n.as<SemanticNode::Kind::ExpressionStatement>();
        /* (c: a discarded prvalue is materialized, [expr.context]/2,
           which a scalar's needs nothing for; d: a constructor's
           statement for one object kind) */
        if (evaluated.variant() && !r.variant)
            return refuse("a statement of a constructor variant");
        /* [class.base.init]/13: a virtual base is the complete object
           variants' to construct and destroy */
        if (of_other_variant(n))
            return true;
        FullExpression whole(*this);
        return discard(evaluated.expression()) && whole.end();
    }
    case SemanticNode::Kind::ArrayLoop: {
        auto loop = n.as<SemanticNode::Kind::ArrayLoop>();
        SemanticIndex substatement = loop.substatement();
        Value slot = b->slot(8, 8);
        Place counter = {.address = slot, .scalar = Scalar::I64, .align = 8};
        auto count = static_cast<int64_t>(loop.elements());
        int64_t first = 0, step = 1, end = count;
        if (loop.backwards()) {
            first = count - 1;
            step = -1;
            end = -1;
        }
        b->store(counter, b->integer(vir::Type::I64, first));
        /* [except.ctor]/3: the elements built are destroyed if a later one
           throws */
        SemanticIndex built = substatement;
        for (uint32_t depth = 0;
             built && node(built).kind != SemanticNode::Kind::Construct;
             depth++) {
            if (depth == 4)
                built = {};
            else
                built = node(built).children()[0];
        }
        QualifiedType destructible;
        /* (no construction found: guarded) */
        bool trivial =
            built && !a.emitted_destructor(node(built).type, destructible);
        /* (an assignment's or a destruction's loop constructs nothing) */
        const SemanticNode &each = node(substatement);
        if (each.kind == SemanticNode::Kind::ExpressionStatement &&
            each.as<SemanticNode::Kind::ExpressionStatement>().expression()) {
            const SemanticNode &x =
                node(each.as<SemanticNode::Kind::ExpressionStatement>()
                         .expression());
            if (x.kind != SemanticNode::Kind::Construct &&
                !(x.kind == SemanticNode::Kind::Assignment &&
                  x.as<SemanticNode::Kind::Assignment>().member_store()))
                trivial = true;
        }
        Cleanup whole;
        if (!trivial && built && !loop.backwards() &&
            node(substatement).children()[0] == built &&
            node(built).as<SemanticNode::Kind::Construct>().object() &&
            record(node(built).type).kind == Type::Kind::ClassType &&
            node(node(built).as<SemanticNode::Kind::Construct>().object())
                    .kind == SemanticNode::Kind::Subscript) {
            /* element 0's address is the array's */
            Value current = array_index;
            array_index = b->integer(vir::Type::I64, 0);
            Address first_element;
            if (!address_of(
                    node(built).as<SemanticNode::Kind::Construct>().object(),
                    first_element))
                return false;
            array_index = current;
            cleanup_of(node(built).type, first_element.at, whole);
            whole.step = a.size_of_type(node(built).type);
            whole.eh_only = true;
        }
        Label head = b->label(), body = b->label(), done = b->label();
        b->place(head);
        b->branch_if(b->compare(Compare::Ne, b->load(counter),
                                b->integer(vir::Type::I64, end), true),
                     body, done);
        b->place(body);
        Value outer = array_index;
        array_index = b->load(counter);
        auto mark = cleanups.size();
        if (whole.step) {
            Cleanup so_far = whole;
            so_far.built = counter.address;
            cleanups.append(so_far);
        }
        uint32_t spare = 0;
        uint32_t *counted = &partial;
        if (trivial || whole.step)
            counted = &spare;
        Counted guarded(*counted);
        Counted repeated(branches);
        bool ok = statement(substatement);
        forget(mark, [](const Cleanup &c) { return c.eh_only; });
        array_index = outer;
        if (!ok)
            return false;
        b->store(counter,
                 b->binary(::codegen::gen::Binary::Add, b->load(counter),
                           b->integer(vir::Type::I64, step), false, false));
        b->branch(head);
        b->place(done);
        if (whole.step && initializing_members) {
            whole.count = static_cast<uint64_t>(count);
            cleanups.append(whole);
        }
        return true;
    }
    case SemanticNode::Kind::DeclarationStatement:
        return declaration(n);
    case SemanticNode::Kind::GnuAsmStatement:
        /* (by the table's own entry: the unit finds its asm record by the
           node's address, which a copy does not have) */
        return asm_statement(node(index));
    case SemanticNode::Kind::IdentifierLabel:
        return identifier_label(n);
    case SemanticNode::Kind::GotoStatement:
        return goto_statement(n);
    case SemanticNode::Kind::AssumeStatement:
        /* [dcl.attr.assume]: not evaluated, and may be ignored */
        return true;
    case SemanticNode::Kind::IfStatement:
    case SemanticNode::Kind::SwitchStatement: {
        /* [stmt.if]/3, [stmt.switch]/7: an init-statement before the
           statement, in a block around both */
        /* (-g: the C lowering's block around them) */
        SemanticIndex init = {}, cond = {};
        if (n.kind == SemanticNode::Kind::IfStatement) {
            auto chosen = n.as<SemanticNode::Kind::IfStatement>();
            init = chosen.init();
            cond = chosen.condition();
        } else {
            auto chosen = n.as<SemanticNode::Kind::SwitchStatement>();
            init = chosen.init();
            cond = chosen.condition();
        }
        bool wrapped =
            init || (cond && node(cond).kind ==
                                 SemanticNode::Kind::ConditionDeclaration);
        if (wrapped)
            debug_event(::codegen::gen::DebugEvent::Enter, 0);
        bool done = false;
        if (!init) {
            done = selection(n);
        } else {
            auto mark = cleanups.size();
            done = statement(init) && selection(n) && leave(mark, true);
        }
        if (wrapped)
            debug_event(::codegen::gen::DebugEvent::Leave, 0);
        return done;
    }
    case SemanticNode::Kind::WhileStatement:
    case SemanticNode::Kind::ForStatement: {
        bool is_for = n.kind == SemanticNode::Kind::ForStatement;
        auto outer = cleanups.size();
        SemanticIndex cond = {}, step = {}, body = {}, init = {};
        if (!is_for) {
            auto loop = n.as<SemanticNode::Kind::WhileStatement>();
            cond = loop.condition();
            body = loop.substatement();
        } else {
            auto loop = n.as<SemanticNode::Kind::ForStatement>();
            init = loop.init();
            /* (-g: the C lowering's block around the init-statement and the
               loop) */
            if (init && node(init).kind != SemanticNode::Kind::NullStatement)
                debug_event(::codegen::gen::DebugEvent::Enter, 0);
            if (!statement(init))
                return false;
            cond = loop.condition();
            step = loop.step();
            body = loop.substatement();
        }
        Label head = b->label(), enter = b->label(), next = b->label(),
              exit = b->label(), ended = b->label();
        /* [stmt.while]/2: a variable the condition declares is made and
           destroyed each iteration (a for's after its expression,
           [stmt.for]/1), and when the condition is false */
        auto declared = cleanups.size();
        b->place(head);
        if (cond) {
            if (!condition(cond, enter, ended))
                return false;
        }
        auto held = cleanups.size();
        if (cond) {
            b->place(ended);
            if (!leave(declared, false))
                return false;
            b->branch(exit);
        }
        b->place(enter);
        loops.append({.exit = exit,
                      .next = next,
                      .cleanups = declared,
                      .next_cleanups = held});
        if (!statement(body))
            return false;
        loops.resize(loops.size() - 1);
        b->place(next);
        if (step) {
            FullExpression whole(*this);
            if (!discard(step) || !whole.end())
                return false;
        }
        if (!leave(declared, true))
            return false;
        b->branch(head);
        b->place(exit);
        if (init && node(init).kind != SemanticNode::Kind::NullStatement)
            debug_event(::codegen::gen::DebugEvent::Leave, 0);
        return leave(outer, true);
    }
    case SemanticNode::Kind::DoStatement: {
        Label top = b->label(), next = b->label(), exit = b->label();
        b->place(top);
        auto inside = cleanups.size();
        loops.append({.exit = exit,
                      .next = next,
                      .cleanups = inside,
                      .next_cleanups = inside});
        auto loop = n.as<SemanticNode::Kind::DoStatement>();
        if (!statement(loop.substatement()))
            return false;
        loops.resize(loops.size() - 1);
        b->place(next);
        if (!condition(loop.condition(), top, exit))
            return false;
        b->place(exit);
        return true;
    }
    case SemanticNode::Kind::BreakStatement:
    case SemanticNode::Kind::ContinueStatement: {
        size_t i = loops.size();
        while (i > 0 && n.kind == SemanticNode::Kind::ContinueStatement &&
               loops[i - 1].is_switch)
            i--;
        if (!i)
            return refuse("a break or continue outside a loop");
        const Loop &l = loops[i - 1];
        uint32_t mark = l.cleanups;
        if (n.kind == SemanticNode::Kind::ContinueStatement)
            mark = l.next_cleanups;
        if (!leave(mark, false))
            return false;
        if (n.kind == SemanticNode::Kind::BreakStatement)
            b->branch(l.exit);
        else
            b->branch(l.next);
        return true;
    }
    case SemanticNode::Kind::IndirectGotoStatement: {
        /* [ext:gnu_labels_as_values]: no destructor runs (the analysis
           checked that no target leaves an object's scope) */
        if (!inlined.empty())
            return refuse("a label in an always_inline function");
        FullExpression whole(*this);
        Value target =
            value(n.as<SemanticNode::Kind::IndirectGotoStatement>().address());
        if (!target || !whole.end())
            return false;
        if (!b->is_terminated())
            b->indirect_branch(target);
        return true;
    }
    case SemanticNode::Kind::TryStatement:
        begin_try(n);
        return statement(n.as<SemanticNode::Kind::TryStatement>().block()) &&
               end_try(n, false);
    case SemanticNode::Kind::CaseLabel:
    case SemanticNode::Kind::DefaultLabel: {
        size_t i = case_targets.size();
        while (i > 0 && case_targets[i - 1].node != index)
            i--;
        if (!i)
            return refuse("a case label outside its switch");
        b->place(case_targets[i - 1].label);
        return statement(n.children()[0]);
    }
    case SemanticNode::Kind::CoroutineReturn:
        return coroutine_return(n);
    case SemanticNode::Kind::ReturnStatement: {
        /* the operand's temporaries, destroyed with the locals */
        FullExpression returned_operand(*this);
        if (!inlined.empty())
            return inline_return(n);
        auto returned = n.as<SemanticNode::Kind::ReturnStatement>();
        SemanticIndex operand = returned.operand();
        /* (a musttail call not made by call_symbol is refused at the end of
           the function) */
        if (returned.musttail()) {
            SemanticIndex call = operand;
            /* (a reference result: the lvalue the call gives, bound) */
            if (call && node(call).kind == SemanticNode::Kind::BindReference &&
                node(node(call)
                         .as<SemanticNode::Kind::BindReference>()
                         .operand())
                        .category != ValueCategory::Prvalue)
                call = node(call)
                           .as<SemanticNode::Kind::BindReference>()
                           .operand();
            if (!call || node(call).kind != SemanticNode::Kind::Call)
                return refuse("a musttail return of this form");
            tail_node = node(call);
            tail_wanted++;
        }
        if (!has_result) {
            if (operand && !discard(operand))
                return false;
            return return_void();
        }
        if (!operand)
            return refuse("a return without a value");
        if (result_argument.aggregate && named_return &&
            a.index_of(a.returned_variable(operand)) ==
                a.index_of(named_return))
            return return_named();
        if (result_argument.aggregate)
            return return_object(operand);
        QualifiedType to;
        Value v;
        if (referee_of(record(a.entity_table[r.function].type).operand, to))
            v = reference(operand);
        else
            v = value(operand);
        if (!v)
            return false;
        /* [stmt.return]/3: the value, then the destruction of the
           locals */
        if (!leave(0, false))
            return false;
        b->return_value(b->to_piece(v, result_scalar));
        return true;
    }
    default:
        return refuse(semantic_kind_name(n.kind));
    }
}

} // namespace cplusplus::codegen::virbuild
