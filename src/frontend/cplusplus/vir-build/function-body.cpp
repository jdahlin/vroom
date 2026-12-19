/* function-body: part of the emitter of one function (function-internal.h) */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

bool Emitter::signature_of(QualifiedType function_type, bool with_this,
                           Signature &signature, Argument &result,
                           bool &returns, OwnedArray<Argument> &parameters,
                           bool with_vtt) const
{
    const Type &f = record(function_type);
    signature_reason = "not a function type";
    if (f.kind != Type::Kind::Function)
        return false;
    if (f.variadic)
        signature.variadic();
    if (r.windows)
        signature.microsoft();
    returns = true;
    const Type &rt = record(f.operand);
    if (rt.kind == Type::Kind::Fundamental &&
        rt.fundamental == FundamentalType::Void)
        returns = false;
    else if (!argument_of(f.operand, true, result)) {
        signature_reason = passing_reason(f.operand);
        return false;
    } else if (result.aggregate)
        signature.result(result.passing);
    else
        signature.result(result.scalar);
    if (with_this)
        signature.parameter(Scalar::Ptr);
    if (with_vtt)
        signature.parameter(Scalar::Ptr);
    for (QualifiedType p :
         a.type_table.parameters(function_type.unqualified())) {
        Argument x;
        if (!argument_of(p, false, x)) {
            signature_reason = passing_reason(p);
            return false;
        }
        if (x.aggregate && !x.indirect)
            signature.parameter(x.passing);
        else
            signature.parameter(x.scalar);
        parameters.append(x);
    }
    return true;
}

void Emitter::collect_cases(SemanticIndex statement)
{
    if (!statement)
        return;
    const SemanticNode &n = node(statement);
    if (n.kind < SemanticNode::Kind::Block ||
        n.kind > SemanticNode::Kind::NullStatement ||
        n.kind == SemanticNode::Kind::SwitchStatement ||
        n.kind == SemanticNode::Kind::DeclarationStatement ||
        n.kind == SemanticNode::Kind::ExpressionStatement ||
        n.kind == SemanticNode::Kind::ReturnStatement)
        return;
    if (n.kind == SemanticNode::Kind::CaseLabel ||
        n.kind == SemanticNode::Kind::DefaultLabel)
        case_targets.append({.node = statement, .label = b->label()});
    if (n.kind == SemanticNode::Kind::Block ||
        n.kind == SemanticNode::Kind::Declarations) {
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
        for (uint32_t i = 0; i < count; i++)
            collect_cases(items[i]);
        return;
    }
    if (n.kind == SemanticNode::Kind::TryStatement)
        return;
    for (SemanticIndex child : n.children())
        collect_cases(child);
}

/* whether control can enter the statement other than at its start */
bool Emitter::has_label(SemanticIndex statement) const
{
    if (!statement)
        return false;
    /* only a statement's substatements: the other fields are not all
       nodes */
    const SemanticNode &n = node(statement);
    switch (n.kind) {
    case SemanticNode::Kind::CaseLabel:
    case SemanticNode::Kind::DefaultLabel:
    case SemanticNode::Kind::IdentifierLabel:
        return true;
    case SemanticNode::Kind::Block:
    case SemanticNode::Kind::Declarations: {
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
        for (uint32_t i = 0; i < count; i++)
            if (has_label(items[i]))
                return true;
        return false;
    }
    case SemanticNode::Kind::IfStatement: {
        auto chosen = n.as<SemanticNode::Kind::IfStatement>();
        return has_label(chosen.substatement()) ||
               has_label(chosen.otherwise());
    }
    case SemanticNode::Kind::WhileStatement:
        return has_label(
            n.as<SemanticNode::Kind::WhileStatement>().substatement());
    case SemanticNode::Kind::SwitchStatement:
        return has_label(
            n.as<SemanticNode::Kind::SwitchStatement>().substatement());
    case SemanticNode::Kind::DoStatement:
        return has_label(
            n.as<SemanticNode::Kind::DoStatement>().substatement());
    case SemanticNode::Kind::ForStatement:
        return has_label(
            n.as<SemanticNode::Kind::ForStatement>().substatement());
    default:
        return false;
    }
}

/* [stmt.switch]/5: control goes to the case label whose constant equals
   the condition's value, else to the default label, else past the
   statement */
bool Emitter::selection(const SemanticNode &n)
{
    if (n.kind == SemanticNode::Kind::SwitchStatement)
        return switch_statement(n);
    auto chosen = n.as<SemanticNode::Kind::IfStatement>();
    /* if consteval: at run time only the other substatement */
    if (chosen.mode() == 2)
        return statement(chosen.otherwise());
    if (chosen.mode() == 1) {
        /* [stmt.if]/2: if constexpr, or [impl.clang] a constant
           condition: the substatement it selects */
        SemanticIndex selected = chosen.otherwise(),
                      other = chosen.substatement();
        if (chosen.selected()) {
            selected = chosen.substatement();
            other = chosen.otherwise();
        }
        if (!has_label(other))
            return statement(selected);
        /* a jump reaches into the other: built too, entered only so */
        Label done = b->label();
        if (!statement(selected))
            return false;
        if (!b->is_terminated())
            b->branch(done);
        b->place(b->label());
        if (!statement(other))
            return false;
        b->place(done);
        return true;
    }
    Label then = b->label(), otherwise = b->label(), done = b->label();
    auto declared = cleanups.size();
    if (!condition(chosen.condition(), then, otherwise))
        return false;
    b->place(then);
    if (!statement(chosen.substatement()))
        return false;
    if (!b->is_terminated())
        b->branch(done);
    b->place(otherwise);
    if (!statement(chosen.otherwise()))
        return false;
    b->place(done);
    return leave(declared, true);
}

/* a switch of this many labels is one VIR switch (jump table, bit set or
   search by the target's lowering); fewer stay a chain of compares */
constexpr uint32_t SWITCH_ARMS_MIN = 4;

/* the case labels first..last as one VIR switch on v (of scalar s), false
   when two of them overlap (the chain keeps their order) */
bool Emitter::switch_dispatch(Value v, Scalar s, Label fallback, uint32_t first,
                              uint32_t last)
{
    Scalar width = Scalar::I32;
    /* (an unsigned 64-bit selector too: its case values need the 64 bits) */
    if (::codegen::gen::scalar_size(s) == 8)
        width = Scalar::I64;
    uint64_t mask = 0xffffffffu;
    if (width == Scalar::I64)
        mask = ~uint64_t{0};
    OwnedArray<::codegen::gen::SwitchArm> arms;
    for (uint32_t i = first; i < last; i++) {
        const SemanticNode &c = node(case_targets[i].node);
        if (c.kind == SemanticNode::Kind::DefaultLabel)
            continue;
        auto label = c.as<SemanticNode::Kind::CaseLabel>();
        uint64_t lo = label.low() & mask, hi = lo;
        if (label.range_end()) {
            /* (a GNU range lo ... hi) */
            uint64_t top = node(label.range_end()).value;
            hi = top & mask;
            bool empty = hi < lo;
            if (::codegen::gen::scalar_is_signed(s))
                empty = static_cast<int64_t>(top) <
                        static_cast<int64_t>(label.low());
            if (empty)
                continue;
        }
        Label to = case_targets[i].label;
        if (lo > hi) {
            /* (a signed range across the sign: VIR's are unsigned) */
            arms.append({.lo = lo, .hi = mask, .target = to});
            lo = 0;
        }
        arms.append({.lo = lo, .hi = hi, .target = to});
    }
    std::sort(arms.begin(), arms.end(),
              [](const ::codegen::gen::SwitchArm &x,
                 const ::codegen::gen::SwitchArm &y) { return x.lo < y.lo; });
    for (uint32_t i = 1; i < arms.size(); i++)
        if (arms[i].lo <= arms[i - 1].hi)
            return false;
    Value selector = v;
    if (width != s)
        selector = b->convert(v, s, width);
    b->switch_on(selector, fallback, arms.data(), arms.size());
    return true;
}

bool Emitter::switch_statement(const SemanticNode &n)
{
    /* [stmt.pre]/5: a variable the condition declares lives to the end of
       the statement */
    auto declared = cleanups.size();
    auto chosen = n.as<SemanticNode::Kind::SwitchStatement>();
    SemanticIndex selector = chosen.condition();
    if (node(selector).kind == SemanticNode::Kind::ConditionDeclaration) {
        auto declares =
            node(selector).as<SemanticNode::Kind::ConditionDeclaration>();
        if (!declaration(node(declares.declaration())))
            return false;
        selector = declares.condition();
    }
    /* [impl.clang]: a constant condition (c) is the condition's value */
    if (chosen.constant_condition())
        selector = chosen.constant_condition();
    /* [ext:gnu_int128] an __int128 condition: its two words, each case compared
       with both (the case values are analysis's 64 bits, extended) */
    Wide w = wide_kind(node(selector).type);
    bool is_wide = is_int128(w);
    Scalar s = Scalar::I64;
    if (!is_wide && (!scalar_of(node(selector).type, s) ||
                     ::codegen::gen::scalar_is_float(s)))
        return refuse("a switch condition that is not an integer");
    Value v, high;
    {
        FullExpression whole(*this);
        if (is_wide) {
            Address x;
            if (!wide_operand(selector, x))
                return false;
            v = word_at(x, 0);
            high = word_at(x, 1);
        } else {
            v = value(selector);
        }
        if (!v || !whole.end())
            return false;
    }
    vir::Type t = ::codegen::gen::scalar_type(s);
    auto first = case_targets.size();
    collect_cases(chosen.substatement());
    auto last = case_targets.size();
    Label exit = b->label(), fallback = exit;
    for (uint32_t i = first; i < last; i++)
        if (node(case_targets[i].node).kind == SemanticNode::Kind::DefaultLabel)
            fallback = case_targets[i].label;
    bool dispatched = !is_wide && last - first >= SWITCH_ARMS_MIN &&
                      switch_dispatch(v, s, fallback, first, last);
    for (uint32_t i = first; i < last && !dispatched; i++) {
        const SemanticNode &c = node(case_targets[i].node);
        if (c.kind == SemanticNode::Kind::DefaultLabel)
            continue;
        auto label = c.as<SemanticNode::Kind::CaseLabel>();
        auto lo = static_cast<int64_t>(label.low());
        if (is_wide && label.range_end())
            return refuse("a GNU case range in a switch on a 128-bit integer");
        /* an empty GNU range lo ... hi matches nothing */
        if (label.range_end()) {
            auto top = node(label.range_end()).value;
            bool empty_range = top < label.low();
            if (::codegen::gen::scalar_is_signed(s))
                empty_range = static_cast<int64_t>(top) < lo;
            if (empty_range)
                continue;
        }
        Label next = b->label();
        Value hit;
        if (label.range_end()) {
            /* (a GNU case range lo ... hi: (v - lo) <= (hi - lo),
               unsigned) */
            /* (unsigned: the width may not fit the signed type) */
            auto width = static_cast<int64_t>(
                static_cast<uint64_t>(node(label.range_end()).value) -
                label.low());
            Value offset = b->binary(::codegen::gen::Binary::Sub, v,
                                     b->integer(t, lo), false, false);
            hit = b->compare(::codegen::gen::Compare::Le, offset,
                             b->integer(t, width), false);
        } else if (is_wide) {
            /* (64 bits cannot say whether an unsigned case above 2^63 had
               high bits set) */
            if (w == Wide::Unsigned128 && lo < 0)
                return refuse("a case above 2^63 in a switch on an unsigned "
                              "128-bit integer");
            uint64_t top = 0;
            if (lo < 0)
                top = ~uint64_t{0};
            Value low_differs =
                op(::codegen::gen::Binary::Xor, v, word(label.low()));
            Value high_differs =
                op(::codegen::gen::Binary::Xor, high, word(top));
            hit = b->compare(
                ::codegen::gen::Compare::Eq,
                op(::codegen::gen::Binary::Or, low_differs, high_differs),
                word(0), false);
        } else {
            hit = b->compare(::codegen::gen::Compare::Eq, v, b->integer(t, lo),
                             false);
        }
        b->branch_if(hit, case_targets[i].label, next);
        b->place(next);
    }
    if (!dispatched)
        b->branch(fallback);
    /* (statements before the first label are reached by no path) */
    Label unreachable = b->label();
    b->place(unreachable);
    Loop l;
    l.exit = exit;
    l.cleanups = cleanups.size();
    l.is_switch = true;
    loops.append(l);
    bool built = statement(chosen.substatement());
    loops.resize(loops.size() - 1);
    case_targets.resize(first);
    if (!built)
        return false;
    b->place(exit);
    return leave(declared, true);
}

bool Emitter::declares(SemanticIndex block, EntityIndex e) const
{
    const SemanticNode &n = node(block);
    if (n.kind == SemanticNode::Kind::DeclarationStatement)
        return n.declared_a() == e;
    if (n.kind != SemanticNode::Kind::Block &&
        n.kind != SemanticNode::Kind::Declarations)
        return false;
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
    for (uint32_t i = 0; i < count; i++) {
        const SemanticNode &item = node(items[i]);
        if (item.kind != SemanticNode::Kind::Block && declares(items[i], e))
            return true;
    }
    return false;
}

const char *Emitter::passing_reason(QualifiedType t) const
{
    switch (record(t).kind) {
    case Type::Kind::Fundamental:
        return "a parameter or result of a fundamental type with no scalar "
               "form";
    case Type::Kind::ClassType:
        return "a parameter or result of a class the calling convention "
               "rules do not cover yet";
    case Type::Kind::PointerToMember:
        return "a parameter or result of a pointer to member";
    default:
        return "a parameter or result of a type of a kind with no passing rule";
    }
}

Address Emitter::temporary_object(QualifiedType t)
{
    /* (rounded up to whole words: an aggregate's pieces are stored whole) */
    uint64_t size = (a.size_of_type(t) + 7) & ~static_cast<uint64_t>(7);
    uint32_t align = align_of(t);
    align = std::max<uint32_t>(align, 8);
    return {.at = local_slot(size, align), .align = align};
}

bool Emitter::build(vir::Function *f)
{
    const Entity &x = a.entity_table[r.function];
    if (x.kind != Entity::Kind::Function || !x.definition)
        return refuse("not a function definition");
    /* [dcl.fct.def.coroutine]/5: the body a coroutine's is replaced by is
       not built */
    if (x.coroutine)
        return refuse("a coroutine");
    const SemanticNode &body = node(x.definition);
    if (body.kind != SemanticNode::Kind::FunctionBody)
        return refuse("a definition whose body is not a function body");
    auto parts = body.as<SemanticNode::Kind::FunctionBody>();
    /* [class.this]/1: a non-static member function's `this` is the first
       parameter entity */
    uint32_t declared = record(x.type).parameter_count;
    bool with_this = parts.parameters_count() == declared + 1;
    if (!with_this && parts.parameters_count() != declared)
        return refuse("parameters that are not the function type's");
    Signature signature;
    OwnedArray<Argument> declared_arguments;
    bool with_vtt = r.variant == 2;
    if (!signature_of(x.type, with_this, signature, result_argument, has_result,
                      declared_arguments, with_vtt))
        return refuse(signature_reason);
    result_scalar = result_argument.scalar;
    bool returns_this = structors_return_this() &&
                        (x.special == Entity::SpecialMember::Constructor ||
                         x.special == Entity::SpecialMember::Destructor);
    if (returns_this)
        signature.result(Scalar::Ptr);
    FunctionBuilder builder(f, r.target, r.symbol, signature, r.windows);
    b = builder;
    /* -g: what runs before the first statement is the prologue's, at the
       function's own location, which the code generator puts for 0 */
    if (r.has_locations)
        b->location(0);
    if (record(a.entity_table[r.function].type).variadic)
        b->variadic();
    CheckedSpan<const uint32_t> items =
        a.semantics.items(parts.parameters_first());
    OwnedArray<Argument> arguments;
    for (uint32_t i = 0; i < parts.parameters_count(); i++) {
        if (with_this && i == 0) {
            Argument t;
            t.type = a.entity_table[a.declared_of_field(items[0])].type;
            t.scalar = Scalar::Ptr;
            arguments.append(t);
        } else {
            const Argument &p =
                declared_arguments[i - static_cast<uint32_t>(with_this)];
            arguments.append(p);
        }
    }
    /* each parameter's entity, 0 for the VTT's, which follows this */
    OwnedArray<uint32_t> entities;
    for (uint32_t i = 0; i < parts.parameters_count(); i++) {
        entities.append(items[i]);
        if (i == 0 && with_vtt)
            entities.append(0);
    }
    if (with_vtt) {
        OwnedArray<Argument> with;
        for (uint32_t i = 0; i < arguments.size(); i++) {
            with.append(arguments[i]);
            if (i == 0) {
                Argument v;
                v.scalar = Scalar::Ptr;
                with.append(v);
            }
        }
        arguments.clear();
        for (const Argument &p : with)
            arguments.append(p);
    }
    auto count = arguments.size();
    if (r.variant)
        structor_this = a.declared_in_field(items[0]);
    /* SPEC-vir.md 9.3: every param first */
    if (has_result && result_argument.aggregate &&
        result_argument.passing.kind == Passing::Kind::Result)
        result_object = b->result_pointer();
    if (has_result && result_argument.aggregate) {
        named_return = a.named_return_variable(parts.block());
        /* (one in an inner block with a destructor is destroyed when its
           block is left without a return) */
        QualifiedType destructible;
        named_inner = named_return &&
                      !declares(parts.block(), a.index_of(named_return)) &&
                      a.emitted_destructor(result_argument.type, destructible);
    }
    OwnedArray<Value> pieces;
    OwnedArray<uint32_t> first_piece;
    for (uint32_t i = 0; i < count; i++) {
        const Argument &p = arguments[i];
        first_piece.append(pieces.size());
        Value incoming;
        if (!p.aggregate || p.indirect) {
            pieces.append(b->parameter(i, p.scalar));
        } else if (p.passing.kind == Passing::Kind::Registers) {
            for (uint32_t k = 0; k < p.passing.pieces; k++)
                pieces.append(b->parameter_piece(i, k, p.passing.classes[k]));
        } else {
            /* (the bytes' address, SPEC-vir.md 9.3) */
            pieces.append(b->parameter(i, Scalar::Ptr));
            incoming = pieces.back();
        }
        memory_parameters.append(incoming);
    }
    if (with_vtt)
        vtt_parameter = pieces[first_piece[1]];
    if (returns_this)
        returned_this = pieces[first_piece[0]];
    /* [dcl.fct.def.coroutine]: the frame, which the parameters' copies are
       in */
    size_t coroutine_locals = locals.size();
    if (x.coroutine) {
        /* [dcl.fct.def.coroutine]/9: the promise's operator new is called
           with the parameters, which the allocation reads from stack slots
           of their own (the frame does not exist yet) */
        SemanticAnalysis::CoroutineRecord known;
        if (coroutine_find(known) && known.allocation_function) {
            for (uint32_t i = 0; i < count; i++) {
                const Argument &p = arguments[i];
                if (!entities[i])
                    continue;
                if (p.aggregate) {
                    /* (the incoming object, or a copy of its pieces on the
                       stack: the body's copy is made in the frame) */
                    Local l;
                    l.entity = entity_index_in(entities[i]);
                    l.object = true;
                    l.reference = true;
                    l.referee = p.type;
                    Address at = {.align = align_of(p.type)};
                    if (p.indirect ||
                        p.passing.kind != Passing::Kind::Registers)
                        at.at = pieces[first_piece[i]];
                    else {
                        at = temporary_object(p.type);
                        b->store_pieces(p.passing, at.at, at.align,
                                        pieces.data() + first_piece[i]);
                    }
                    l.place = {.address = at.at,
                               .scalar = Scalar::I8,
                               .align = at.align};
                    locals.append(l);
                    continue;
                }
                Local l;
                EntityIndex e = entity_index_in(entities[i]);
                if (!add_local(e, a.entity_table[e].type, l))
                    return false;
                b->store(l.place,
                         b->from_piece(pieces[first_piece[i]], p.scalar));
                if (with_this && i == 0)
                    this_entity = e;
            }
        }
        if (!coroutine_ramp_open())
            return false;
        locals.resize(coroutine_locals);
        this_entity = EntityIndex();
    }
    for (uint32_t i = 0; i < count; i++) {
        const Argument &p = arguments[i];
        /* (an unnamed parameter the callee destroys is still destroyed) */
        bool unnamed_destroyed =
            !entities[i] && p.aggregate && a.destroyed_by_callee(p.type);
        if (!entities[i] && !unnamed_destroyed)
            continue;
        if (p.aggregate) {
            /* the parameter object: the incoming bytes or the caller's
               temporary, or a slot the pieces are stored to */
            Local l;
            stack_object = true;
            if (entities[i])
                l.entity = a.declared_in_field(entities[i]);
            l.object = true;
            l.reference = true;
            l.referee = p.type;
            Address at = {.align = align_of(p.type)};
            if (p.indirect || p.passing.kind != Passing::Kind::Registers)
                at.at = pieces[first_piece[i]];
            else {
                /* (a coroutine's copy is in the frame, not this object) */
                b->frame_pause(x.coroutine);
                at = temporary_object(p.type);
                b->frame_pause(false);
                b->store_pieces(p.passing, at.at, at.align,
                                pieces.data() + first_piece[i]);
            }
            l.place = {
                .address = at.at, .scalar = Scalar::I8, .align = at.align};
            if (entities[i]) {
                locals.append(l);
                /* (a slot of the address, which the resume function has no
                   use of: on the stack) */
                b->frame_pause(x.coroutine);
                if (p.indirect || p.passing.kind != Passing::Kind::Registers)
                    describe_indirect(a.index_of(l.entity), at.at);
                else
                    describe(l);
                b->frame_pause(false);
                /* [dcl.fct.def.coroutine]/13: the body names the copy */
                if (x.coroutine && !coroutine_copy_parameter(l.entity))
                    return false;
            } else if (x.coroutine) {
                return refuse("a coroutine parameter of class type without a "
                              "name");
            }
            /* [impl.clang] trivial_abi: a class with a destructor passed
               as C's struct is destroyed by the function called */
            Cleanup c;
            if (a.destroyed_by_callee(p.type) && cleanup_of(p.type, at.at, c))
                cleanups.append(c);
            continue;
        }
        Value v = b->from_piece(pieces[first_piece[i]], p.scalar);
        Local l;
        /* (the function type drops a parameter's top-level cv-qualifiers,
           [dcl.fct]/5; its entity keeps them) */
        Optional<sema::Declared> e = a.declared_in_field(entities[i]);
        QualifiedType held;
        if (e)
            held = a.entity_table[*e].type;
        if (!add_local(e, held, l))
            return false;
        b->store(l.place, v);
        if (with_this && i == 0)
            this_entity = e;
    }
    if (this_entity)
        for (const Local &l : locals)
            if (l.entity == this_entity && !l.reference)
                this_value = b->load(l.place);
    /* (always_inline too is left out, as by the C front end) */
    if (r.instruments && !x.gnu_flags.has(GnuFlag::NoInstrument) &&
        !x.gnu_flags.has(GnuFlag::AlwaysInline)) {
        uint32_t enter = 0, exit = 0;
        if (!r.unit.instrument_symbols(&enter, &exit))
            return refuse("the instrumentation hooks");
        instrumented = true;
        b->instrument(enter, exit, r.symbol);
    }
    Label entry, start;
    open_entry(entry, start);
    if (x.coroutine) {
        if (!coroutine_ramp_body())
            return false;
        return finish_function(entry, start);
    }
    if (r.variant == 3) {
        if (!complete_destructor(body))
            return false;
        return finish_function(entry, start);
    }
    /* [class.base.init]/13: the members and bases, then the body; a
       destructor's ([class.dtor]/13): the body, then its members and
       bases */
    /* [except.pre]/1 a function-try-block: around the member
       initializations, the body and a destructor's destruction of the
       subobjects */
    if (parts.handlers())
        begin_try(node(parts.handlers()));
    if (parts.member_initializers()) {
        if (!member_initializations(parts.member_initializers()))
            return false;
    }
    if (parts.destructions()) {
        epilogue = b->label();
        has_epilogue = true;
        epilogue_cleaned = r.exceptions && !parts.handlers() &&
                           subobject_cleanups(parts.destructions());
    }
    debug_body = parts.block();
    if (!statement(parts.block()))
        return false;
    if (has_epilogue) {
        if (!b->is_terminated())
            b->branch(epilogue);
        b->place(epilogue);
        has_epilogue = false;
        if (epilogue_cleaned) {
            /* each subobject destroyed with the ones after it on the pad */
            while (!cleanups.empty()) {
                size_t top = cleanups.size() - 1;
                if (!exit_cleanup(top))
                    return false;
                cleanups.resize(top);
            }
            epilogue_cleaned = false;
        } else {
            destroying_subobjects = true;
            if (!statement(parts.destructions()))
                return false;
        }
    }
    if (parts.handlers() &&
        !end_try(node(parts.handlers()),
                 x.special == Entity::SpecialMember::Constructor ||
                     x.special == Entity::SpecialMember::Destructor))
        return false;
    if (!b->is_terminated() && !has_result && !leave(0, false))
        return false;
    if (!b->is_terminated()) {
        if (!has_result)
            leave_void();
        else if (r.is_main)
            b->return_value(b->to_piece(
                b->integer(::codegen::gen::scalar_type(result_scalar), 0),
                result_scalar));
        else
            /* [stmt.return]/2: flowing off the end of a value-returning
               function is undefined */
            b->trap();
    }
    return finish_function(entry, start);
}

void Emitter::open_entry(Label &entry, Label &start)
{
    if (!clears_flags)
        return;
    entry = b->label();
    start = b->label();
    b->branch(entry);
    b->place(start);
}

bool Emitter::finish_function(Label entry, Label start)
{
    if (tails != tail_wanted)
        return refuse("a musttail call of this form");
    if (!emit_pads())
        return false;
    if (clears_flags) {
        b->place(entry);
        for (Value flag : temporary_flags)
            b->store({.address = flag, .scalar = Scalar::U8, .align = 1},
                     b->integer(vir::Type::I32, 0));
        b->branch(start);
    }
    if (!b->finish())
        return refuse("a VIR limit");
    b->take_named_blocks(r.named_blocks);
    return true;
}

/* [impl.clang] the complete object destructor of a class with virtual
   bases: the base object one with the class's own VTT, then the virtual
   bases destroyed */
bool Emitter::complete_destructor(const SemanticNode &body)
{
    const Entity &x = a.entity_table[r.function];
    /* [class.dtor]/13: the virtual bases are destroyed though the base
       object destructor throws: each on the pad of the call, after the ones
       constructed after it */
    bool throwing = r.exceptions && !function_cannot_throw(x);
    bool cleaned =
        throwing &&
        subobject_cleanups(
            body.as<SemanticNode::Kind::FunctionBody>().destructions(), true);
    if (throwing && !cleaned)
        return refuse("a destructor that may throw");
    SymbolIndex base = r.unit.base_symbol_of(a.function_of(r.function));
    SymbolIndex table =
        r.unit.vtt_symbol_of(a.scope_at(x.enclosing).to_class());
    if (!base || !table)
        return refuse("a destructor variant without a symbol");
    Local self;
    for (const Local &l : locals)
        if (l.entity == structor_this)
            self = l;
    pending_structor = true;
    Value first_operand_3624 = b->symbol_address(base.index);
    Value second_operand_3624 = b->load(self.place);
    Value third_operand_3624 = b->symbol_address(table.index);
    call_symbol(first_operand_3624, x.type, !throwing, second_operand_3624, {},
                none_value, third_operand_3624);
    if (*why)
        return false;
    if (cleaned) {
        while (!cleanups.empty()) {
            size_t top = cleanups.size() - 1;
            if (!exit_cleanup(top))
                return false;
            cleanups.resize(top);
        }
    } else if (!statement(body.as<SemanticNode::Kind::FunctionBody>()
                              .destructions())) {
        return false;
    }
    if (!b->is_terminated())
        leave_void();
    return true;
}

bool Emitter::at_this(SemanticIndex n) const
{
    for (;;) {
        const SemanticNode &x = node(n);
        if (x.kind == SemanticNode::Kind::Entity)
            return structor_this && x.declared_or_none_a() == structor_this;
        if (x.kind == SemanticNode::Kind::Address)
            n = x.as<SemanticNode::Kind::Address>().operand();
        else if (x.kind == SemanticNode::Kind::Indirection)
            n = x.as<SemanticNode::Kind::Indirection>().operand();
        else if (x.kind == SemanticNode::Kind::Conversion &&
                 x.conversion() == ConversionKind::LvalueToRvalue)
            n = x.as<SemanticNode::Kind::Conversion>().operand();
        else
            return false;
    }
}

Value Emitter::subobject_vtt(SemanticIndex index)
{
    if (!r.variant)
        return {};
    const SemanticNode &x = node(index);
    Optional<sema::Declared> base;
    if (x.kind == SemanticNode::Kind::Member &&
        a.entity_table[x.declared_b()].base_subobject &&
        at_this(x.as<SemanticNode::Kind::Member>().object()))
        base = x.declared_b();
    else if (x.kind == SemanticNode::Kind::Indirection) {
        const SemanticNode &p =
            node(x.as<SemanticNode::Kind::Indirection>().operand());
        if (p.kind == SemanticNode::Kind::Conversion &&
            p.conversion() == ConversionKind::DerivedToBase &&
            at_this(p.as<SemanticNode::Kind::Conversion>().operand()))
            base = p.declared_b();
        else if (r.variant == 2 && at_this(index))
            /* [class.base.init]/6: a delegation */
            return vtt_parameter;
    }
    if (!base)
        return {};
    EntityIndex k = a.entity_table[r.function].enclosing;
    uint32_t at = UINT32_MAX;
    if (!r.unit.sub_vtt(a.class_of(k),
                        sema::Base{sema::indexed, a.index_of(base)}, &at))
        return refused("a base without a sub-VTT");
    if (at == UINT32_MAX)
        return {};
    Value table = vtt_parameter;
    if (r.variant != 2) {
        SymbolIndex symbol = r.unit.vtt_symbol_of(a.class_of(k));
        if (!symbol)
            return refused("a VTT not emitted");
        table = b->symbol_address(symbol.index);
    }
    return b->offset(table, int64_t{at} * 8);
}

bool Emitter::of_other_variant(const SemanticNode &n) const
{
    if (n.as<SemanticNode::Kind::ExpressionStatement>().variant() ==
        SemanticAnalysis::complete_object_only)
        return r.variant == 2;
    return r.variant == 3;
}

/* a return from a function without a result: the locals destroyed, then
   a destructor's members and bases */
bool Emitter::return_void()
{
    if (!leave(0, false))
        return false;
    if (has_epilogue)
        b->branch(epilogue);
    else
        leave_void();
    return true;
}

void Emitter::leave_void()
{
    if (returned_this.id)
        b->return_value(returned_this);
    else
        b->return_void();
}

/* [class.dtor]/13, [except.ctor]/3: a destructor body that throws
   destroys the members and bases: one pad cleanup for each Destroy of the
   epilogue block, the first to be destroyed run first.  False (nothing
   pushed) for any other form */
bool Emitter::subobject_cleanups(SemanticIndex block, bool complete)
{
    const SemanticNode &n = node(block);
    if (n.kind != SemanticNode::Kind::Block || !cleanups.empty())
        return false;
    auto list = n.as<SemanticNode::Kind::Block>();
    NodeList items = a.semantics.nodes(list.statements_first());
    OwnedArray<Cleanup> made;
    for (uint32_t i = 0; i < list.statements_count(); i++) {
        const SemanticNode &s = node(items[i]);
        SemanticIndex operand = {};
        bool whole = false;
        SemanticIndex evaluated = {};
        if (s.kind == SemanticNode::Kind::ExpressionStatement)
            evaluated =
                s.as<SemanticNode::Kind::ExpressionStatement>().expression();
        if (evaluated && node(evaluated).kind == SemanticNode::Kind::Destroy) {
            operand =
                node(evaluated).as<SemanticNode::Kind::Destroy>().object();
        } else if (s.kind == SemanticNode::Kind::ArrayLoop &&
                   s.as<SemanticNode::Kind::ArrayLoop>().backwards()) {
            /* a member array's elements, last first: element[i] is
               *(array + i) */
            auto loop = s.as<SemanticNode::Kind::ArrayLoop>();
            const SemanticNode &step = node(loop.substatement());
            SemanticIndex destroy = {};
            if (step.kind == SemanticNode::Kind::ExpressionStatement)
                destroy = step.as<SemanticNode::Kind::ExpressionStatement>()
                              .expression();
            if (!destroy || node(destroy).kind != SemanticNode::Kind::Destroy)
                return false;
            const SemanticNode &each =
                node(node(destroy).as<SemanticNode::Kind::Destroy>().object());
            if (each.kind != SemanticNode::Kind::Subscript)
                return false;
            const SemanticNode &decayed =
                node(each.as<SemanticNode::Kind::Subscript>().base());
            if (decayed.kind != SemanticNode::Kind::Conversion)
                return false;
            operand = decayed.as<SemanticNode::Kind::Conversion>().operand();
            whole = true;
            /* (the base object destructor the complete one calls destroys
               the members: only the virtual bases are the complete one's) */
            if (complete)
                continue;
        } else {
            return false;
        }
        /* (a virtual base's, in the complete object destructor alone) */
        if (!whole && of_other_variant(s))
            continue;
        Address x;
        if (!address_of(operand, x))
            return false;
        Cleanup c;
        if (!cleanup_of(node(operand).type, x.at, c))
            return false;
        c.vtt = subobject_vtt(operand);
        if (*why)
            return false;
        c.eh_only = true;
        made.append(c);
    }
    for (size_t i = made.size(); i-- > 0;)
        cleanups.append(made[i]);
    return true;
}

bool Emitter::member_initializations(SemanticIndex block)
{
    const SemanticNode &n = node(block);
    QualifiedType element;
    /* (a delegating constructor's is the one initialization, not a block:
       the whole object is destroyed if the body then throws) */
    if (n.kind != SemanticNode::Kind::Block) {
        if (!statement(block))
            return false;
        /* (a destructor's vptr store holds no constructed subobject) */
        if (!r.exceptions || a.entity_table[r.function].special !=
                                 Entity::SpecialMember::Constructor)
            return true;
        SemanticIndex initializes = {}, object = {};
        if (n.kind == SemanticNode::Kind::ExpressionStatement)
            initializes =
                n.as<SemanticNode::Kind::ExpressionStatement>().expression();
        if (initializes &&
            node(initializes).kind == SemanticNode::Kind::Construct)
            object =
                node(initializes).as<SemanticNode::Kind::Construct>().object();
        if (!object) {
            constructed_members = true;
            return true;
        }
        const SemanticNode &whole = node(initializes);
        if (!a.emitted_destructor(whole.type, element))
            return true;
        Address x;
        if (!address_of(object, x))
            return false;
        Cleanup c;
        cleanup_of(whole.type, x.at, c);
        /* (the destructor variant of the constructor's) */
        c.vtt = subobject_vtt(object);
        if (*why)
            return false;
        c.eh_only = true;
        cleanups.append(c);
        return true;
    }
    auto list = n.as<SemanticNode::Kind::Block>();
    NodeList items = a.semantics.nodes(list.statements_first());
    for (uint32_t i = 0; i < list.statements_count(); i++) {
        initializing_members = true;
        bool ok = statement(items[i]);
        initializing_members = false;
        if (!ok)
            return false;
        const SemanticNode &s = node(items[i]);
        if (!r.exceptions ||
            s.kind != SemanticNode::Kind::ExpressionStatement ||
            of_other_variant(s))
            continue;
        SemanticIndex expression =
            s.as<SemanticNode::Kind::ExpressionStatement>().expression();
        if (!expression)
            continue;
        const SemanticNode &e = node(expression);
        if ((e.kind != SemanticNode::Kind::Construct &&
             e.kind != SemanticNode::Kind::Assignment) ||
            !a.emitted_destructor(e.type, element))
            continue;
        SemanticIndex target = {};
        if (e.kind == SemanticNode::Kind::Construct)
            target = e.as<SemanticNode::Kind::Construct>().object();
        else
            target = e.as<SemanticNode::Kind::Assignment>().left();
        if (!target) {
            constructed_members = true;
            continue;
        }
        Address x;
        if (!address_of(target, x))
            return false;
        Cleanup c;
        cleanup_of(e.type, x.at, c);
        c.vtt = subobject_vtt(target);
        if (*why)
            return false;
        c.eh_only = true;
        cleanups.append(c);
    }
    return true;
}

/* [stmt.return]/2: the operand initializes the result object: the
   caller's (sret) or a temporary whose pieces are returned */
bool Emitter::return_named()
{
    if (named_flag)
        b->store({.address = named_flag, .scalar = Scalar::U8, .align = 1},
                 b->integer(vir::Type::I32, 0));
    if (!leave(0, false))
        return false;
    clear_pad_flag(named_flag);
    const Passing &p = result_argument.passing;
    std::array<Value, 4> pieces;
    if (p.kind == Passing::Kind::Registers)
        b->load_pieces(p, named_object.at, named_object.align, pieces.data());
    b->return_pieces(p, pieces.data());
    return true;
}

bool Emitter::return_object(SemanticIndex operand)
{
    const Passing &p = result_argument.passing;
    Address at;
    if (p.kind == Passing::Kind::Result)
        at = {.at = result_object, .align = align_of(result_argument.type)};
    else
        at = temporary_object(result_argument.type);
    if (!initialize(at, result_argument.type, operand))
        return false;
    if (!leave(0, false))
        return false;
    std::array<Value, 4> pieces;
    if (p.kind == Passing::Kind::Registers)
        b->load_pieces(p, at.at, at.align, pieces.data());
    b->return_pieces(p, pieces.data());
    return true;
}

} // namespace cplusplus::codegen::virbuild
