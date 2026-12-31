/*
 * closures.cpp: the records of closure types ([expr.prim.lambda.closure])
 * as the rules establish them (model/closure.h).
 */
module;

#include <algorithm>
#include <stdint.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema
{

/* [abi:closure-types]: "In the following contexts, however, the
   one-definition rule requires closure types in different translation units
   to "correspond"": the bodies of inline functions and of templates'
   instantiations, a class member function's default arguments, default
   member initializers and the initializers of inline variables
   (closures_written_in()).  (A lambda-expression's function call operator
   is inline.) */
bool Context::closure_numbered(Closure closure)
{
    auto context = closure.context();
    if (!context || closure.is_unit_local())
        return false;
    auto function = context->as_function();
    if (!function || (closure.default_argument_of() && function->member_of()))
        return true;
    return function->is_inline() ||
           function->constexpr_kind() != ConstexprKind::None ||
           function->specialization() || function->instantiated_from() ||
           function->is_templated();
}

Class Context::declare_closure(Location at, Optional<Function> enclosing)
{
    /* (no member of the scope it is in: no name finds it) */
    DeclarationIndex declared =
        create(Name(0), at,
               {.detail = DeclarationDetail::class_type(storage.classes.next()),
                .defined = false,
                .internal = false},
               current);
    storage.classes.append(
        Storage::ClassRecord{.members = region(declared, ScopeKind::Class),
                             .key = ClassKey::Class,
                             .first_base = storage.bases.next(),
                             .first_virtual_base = storage.bases.next()});
    hide(declared);
    Class made(storage, declared);
    ClosureRecord record{.type = made.index()};
    if (auto of = enclosing_initializer_class())
        record.initializer_class = of->index();
    if (enclosing) {
        /* (one list a function: a name counts the earlier ones in it) */
        record.context = enclosing->index();
        record.previous = rare_record(*enclosing).last_closure;
    }
    ClosureIndex index = storage.closures.append(record);
    if (enclosing)
        rare_record(*enclosing).last_closure = index;
    get_record(made).closure = index;
    return made;
}

void Context::closure_call_operator(Closure closure, Declaration call)
{
    storage.closures[closure.index()].call_operator = call.index();
}

void Context::closure_invoker(Function invoker, Function call)
{
    if (auto specialization = call.specialization())
        storage
            .functions[storage.declarations[invoker.index()]
                           .detail.function_record()]
            .specialization = specialization->index();
}

void Context::closure_written_captures(Closure closure, CaptureDefault by)
{
    storage.closures[closure.index()].capture_default = by;
    storage.closures[closure.index()].lambda_capture = true;
}

void Context::closure_written_constexpr(Closure closure)
{
    storage.closures[closure.index()].constexpr_ = true;
}

void Context::closure_pattern(Closure closure, Closure pattern,
                              Optional<uint32_t> element)
{
    storage.closures[closure.index()].element = element;
    storage.closures[closure.index()].pattern = pattern.index();
}

void Context::closure_pattern_levels(Closure closure, uint32_t left)
{
    storage.closures[closure.index()].pattern_levels = left;
}

void Context::closure_level(Closure closure, uint16_t depth,
                            SpecializationIndex arguments)
{
    Optional<ClosureLevelIndex> &first =
        storage.closures[closure.index()].levels;
    first = storage.closure_levels.append(
        {.arguments = arguments, .depth = depth, .next = first});
}

void Context::add_capture(Closure closure, const Capture &capture)
{
    CaptureRecord record{.entity = {},
                         .member = capture.member.index(),
                         .initializer = capture.initializer.index(),
                         .by_copy = capture.kind.by_copy,
                         .object = capture.kind.object,
                         .declared = capture.kind.declared,
                         .directly = capture.kind.directly,
                         .pack = capture.kind.pack,
                         .expansion = capture.kind.expansion,
                         .from = capture.kind.from};
    if (capture.kind.entity)
        record.entity = capture.kind.entity->index();
    CaptureIndex index = storage.captures.append(record);
    ClosureRecord &of = storage.closures[closure.index()];
    if (of.last)
        storage.captures[*of.last].next = index;
    else
        of.first = index;
    of.last = index;
    /* (clang's are private) */
    data_member_accessed(Class(storage, of.type), MemberAccess::Private);
}

void Context::closure_names_pack(Closure closure, const ClosurePack &pack)
{
    for (auto at = closure.first_pack(); at; at = closure.next_pack(*at)) {
        ClosurePack other = closure.pack(*at);
        if (other.parameter == pack.parameter &&
            other.variable == pack.variable)
            return;
    }
    ClosurePackRecord record{.parameter = pack.parameter,
                             .variable = {},
                             .next = closure.first_pack()};
    if (pack.variable)
        record.variable = pack.variable->index();
    storage.closures[closure.index()].packs =
        storage.closure_packs.append(record);
}

ClosurePack Context::named_pack(uint32_t i) const
{
    const ClosurePackRecord &record = storage.closure_packs.begin()[i];
    ClosurePack pack{.parameter = record.parameter, .variable = none_value};
    if (record.variable)
        pack.variable = declaration(*record.variable);
    return pack;
}

void Context::capture_expands(CaptureIndex at)
{
    storage.captures[at].expansion = true;
}

Optional<Function> Context::closure_function() const
{
    /* (an instantiation asked for in a body, a class's or a variable's, is
       in the scope of its template) */
    if (!current.function())
        return none_value;
    auto function = enclosing_function();
    Optional<DeclarationIndex> index;
    if (function)
        index = function->index();
    if (within.instantiates_argument && index == within.argument_used_in)
        return none_value;
    return function;
}

Optional<Class> Context::closure_in(Class instance, Closure pattern) const
{
    Optional<Class> found;
    storage.closures.hack_each([&](const ClosureRecord &record) {
        if (!found && record.pattern == pattern.index() &&
            record.context == instance.index())
            found = Class(storage, record.type);
    });
    return found;
}

Expression Context::keep_written_values(Expression id, uint32_t first)
{
    for (uint32_t i = first; i < written_values.size(); i++) {
        Storage::ArgumentPosition at{written_values[i].position};
        storage.written_values.try_emplace({id.index(), at},
                                           written_values[i].value);
        storage.first_written_values.try_emplace({id.written_variable(), at},
                                                 written_values[i].value);
    }
    written_values.resize(first);
    return id;
}

Expression Context::copy_written_values(Expression made, Expression id)
{
    uint32_t count = specialization(id.written_variable()).argument_count();
    for (uint32_t i = 0; i < count; i++)
        if (auto value = written_value(id, i))
            storage.written_values.try_emplace({made.index(), {i}},
                                               value->index());
    return made;
}

Optional<Expression> Context::written_value(Expression id,
                                            uint32_t position) const
{
    if (auto kept = kept_in(storage.written_values, {id.index(), {position}}))
        return Expression(storage, *kept);
    return none_value;
}

Optional<Expression> Context::written_value(SpecializationIndex id,
                                            uint32_t position) const
{
    if (auto kept = kept_in(storage.first_written_values, {id, {position}}))
        return Expression(storage, *kept);
    return none_value;
}

Optional<Expression> Context::closure_argument(Expression pattern,
                                               Function of) const
{
    if (auto kept =
            kept_in(storage.closure_arguments, {pattern.index(), of.index()}))
        return Expression(storage, *kept);
    return none_value;
}

void Context::keep_closure_argument(Expression pattern, Function of,
                                    Expression value)
{
    storage.closure_arguments.try_emplace({pattern.index(), of.index()},
                                          value.index());
}

ClosureIndex Context::next_closure() const
{
    return storage.closures.next();
}

/* [impl.clang]: the instantiation of a class template makes the closure types
   of its member templates' default arguments once itself, before any use does:
   the first use's come after as many as the pattern has */
Optional<ClosureIndex> Context::last_closure_in(Class c) const
{
    Optional<ClosureIndex> last;
    storage.closures.hack_each([&](const ClosureRecord &record) {
        if (record.context == c.index())
            last = Class(storage, record.type).closure()->index();
    });
    if (last)
        return last;
    if (auto pattern = c.instantiation_pattern())
        return last_closure_in(*pattern);
    return none_value;
}

void Context::closures_written_in(ClosureIndex first, Declaration entity,
                                  uint32_t parameter, bool unit_local)
{
    Optional<ClosureIndex> previous;
    if (entity.as_class() && first.precedes(storage.closures.next()))
        previous = last_closure_in(*entity.as_class());
    for (ClosureIndex at = first; at.precedes(storage.closures.next());
         at = storage.closures.following(at)) {
        ClosureRecord &record = storage.closures[at];
        if (record.context)
            continue;
        record.context = entity.index();
        record.default_argument_of = parameter;
        record.unit_local = unit_local;
        record.previous = previous;
        previous = at;
    }
}

void Context::closures_as_their_patterns(ClosureIndex first)
{
    for (ClosureIndex at = first; at.precedes(storage.closures.next());
         at = storage.closures.following(at)) {
        ClosureRecord &record = storage.closures[at];
        if (record.context || !record.pattern)
            continue;
        const ClosureRecord &pattern = storage.closures[*record.pattern];
        record.context = pattern.context;
        record.previous = pattern.previous;
    }
}

/* [impl.clang]: a lambda-expression in a default argument of `outer`'s
   parameters is of the function `outer` is in, and comes before `outer`
   there, as one in an init-capture does: `first` is the first made after it */
void Context::closures_before(ClosureIndex first, Closure outer)
{
    ClosureRecord &moved = storage.closures[outer.index()];
    if (!moved.context)
        return;
    auto around = declaration(*moved.context).as_function();
    if (!around)
        return;
    Optional<ClosureIndex> &last = rare_record(*around).last_closure;
    for (ClosureIndex at = first; at.precedes(storage.closures.next());
         at = storage.closures.following(at)) {
        ClosureRecord &record = storage.closures[at];
        if (!record.context) {
            record.context = moved.context;
            record.previous = last;
            last = at;
        }
    }
    if (last == Optional<ClosureIndex>(outer.index()))
        return;
    for (ClosureIndex at = *last;; at = *storage.closures[at].previous) {
        ClosureRecord &later = storage.closures[at];
        if (later.previous == Optional<ClosureIndex>(outer.index())) {
            later.previous = moved.previous;
            break;
        }
    }
    moved.previous = last;
    last = outer.index();
}

ExpressionIndex Context::next_expression() const
{
    return storage.expressions.next();
}

/* [basic.def.odr]/2: the names among the potential results of `e`, whose value
   is read */
void Context::mark_value_read(Expression e, uint32_t first)
{
    switch (e.kind()) {
    case ExpressionKind::Name: {
        /* /4: a variable that "has no mutable subobjects" */
        if (auto variable = e.named().as_variable();
            variable && has_mutable(variable->type()))
            return;
        /* (the names in the order they were made) */
        ConstantName *end = constant_names.data() + constant_names.size();
        ConstantName *found =
            std::lower_bound(constant_names.data() + first, end, e,
                             [](const ConstantName &a, Expression b) {
                                 return a.name.index().precedes(b.index());
                             });
        if (found != end && found->name == e)
            found->value_read = true;
        return;
    }
    case ExpressionKind::Member:
        mark_value_read(e.object(), first);
        return;
    /* /2.2: a subscripting operation with an array operand, which is *(a + i)
       of the array's first element */
    case ExpressionKind::Indirection: {
        if (!e.is_array_element() ||
            e.operand().kind() != ExpressionKind::Binary)
            return;
        Expression sum = e.operand();
        for (Expression side : {sum.left(), sum.right()})
            if (side.kind() == ExpressionKind::Conversion &&
                side.conversion() == ConversionKind::ArrayToPointer)
                mark_value_read(side.operand(), first);
        return;
    }
    case ExpressionKind::Conditional: {
        bool condition = true;
        for (Expression operand : e.operands()) {
            if (!condition)
                mark_value_read(operand, first);
            condition = false;
        }
        return;
    }
    /* (x.*m; p->*m has a pointer's value for its left operand) */
    case ExpressionKind::MemberPointerAccess:
        mark_value_read(e.left(), first);
        return;
    case ExpressionKind::Comma:
        mark_value_read(e.right(), first);
        return;
    default:
        return;
    }
}

void Context::find_value_reads(ExpressionIndex from, uint32_t first)
{
    for (ExpressionIndex at = from; at.precedes(storage.expressions.next());
         at = storage.expressions.following(at)) {
        Expression read(storage, at);
        /* [basic.def.odr]/4: "an expression of non-volatile-qualified
           non-class type" (of a class type it stands for a trivial copy
           constructor's call, whose parameter binds to the object) */
        if (read.kind() == ExpressionKind::LvalueToRvalue &&
            !read.type().as_class())
            mark_value_read(read.operand(), first);
    }
}

void Context::find_dependent_names(ExpressionIndex from, uint32_t first)
{
    /* the expressions of one full-expression are one tree: each expression,
       in the order they were made, and the one it is an operand of.  Of
       several that is the last: a call's instantiation makes a callee that
       is dependent, and then the call of the same object */
    struct Node {
        ExpressionIndex expression;
        uint32_t up = 0;
        bool dependent = false;
    };
    OwnedArray<Node, uint32_t> nodes;
    auto node = [&](ExpressionIndex e) {
        const Node *at =
            std::lower_bound(nodes.data(), nodes.data() + nodes.size(), e,
                             [](const Node &a, ExpressionIndex b) {
                                 return a.expression.precedes(b);
                             });
        return static_cast<uint32_t>(at - nodes.data());
    };
    for (ExpressionIndex at = from; at.precedes(storage.expressions.next());
         at = storage.expressions.following(at)) {
        Expression e(storage, at);
        nodes.append(
            {.expression = at,
             .up = nodes.size(),
             .dependent = e.is_type_dependent() || e.is_value_dependent()});
    }
    for (uint32_t own = 0; own < nodes.size(); own++)
        for (Expression operand :
             Expression(storage, nodes[own].expression).operands()) {
            if (operand.index().precedes(from))
                continue;
            uint32_t other = node(operand.index());
            nodes[own].dependent =
                nodes[own].dependent || nodes[other].dependent;
            nodes[other].up = own;
        }
    /* (a name in the place of which its capture is, name_captured(), has an
       operand made after it) */
    for (uint32_t i = 0; i < nodes.size(); i++)
        if (nodes[i].dependent)
            for (uint32_t up = nodes[i].up; !nodes[up].dependent;
                 up = nodes[up].up)
                nodes[up].dependent = true;
    for (uint32_t i = first; i < constant_names.size(); i++) {
        uint32_t whole = node(constant_names[i].name.index());
        while (nodes[whole].up != whole)
            whole = nodes[whole].up;
        constant_names[i].dependent = nodes[whole].dependent;
    }
}

void Context::name_captured(Expression e, Expression as)
{
    storage.expressions[e.index()] = storage.expressions[as.index()];
}

} // namespace cplusplus::sema

} // extern "C++"
