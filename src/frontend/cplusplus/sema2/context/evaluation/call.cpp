/*
 * call.cpp: the evaluation of a call of a constexpr function
 * (evaluator.h): its arguments in objects of its parameters, then its
 * body.
 */
module;

#include <algorithm>
#include <stdint.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema2
{

/* [class.cdtor]/5: what the object at `object` is part of: the virtual
   table it holds says the class, and where in it the object is; none, the
   failure said */
Optional<Evaluator::DynamicType> Evaluator::dynamic_type(Expression at,
                                                         ConstantAddress object)
{
    Optional<ConstantView> in = view(object);
    if (object.base() == Base::Variable) {
        Variable variable =
            *context.declaration(object.declaration()).as_variable();
        Evaluated known = variable_value(at, variable);
        if (!known)
            return none_value;
        in = memory.kept(static_cast<uint32_t>(known.value));
    }
    uint64_t bits = 0;
    if (in && object.offset() + memory.address_bytes() <= in->size &&
        in->mask[object.offset()])
        bits = memory.address_at(in->bytes + object.offset());
    ConstantAddress table = ConstantAddress::from_value(bits);
    if (table.base() != Base::VirtualTable) {
        (void)violated(Violation::OutsideLifetime, at);
        return none_value;
    }
    return DynamicType{
        .of = *context.declaration(table.declaration()).as_class(),
        .offset = table.offset(),
        .whole = object.at_offset(object.offset() - table.offset(), false)};
}

/* [class.virtual]/2: the final overrider of `f` in the dynamic type of
   `object`, which becomes that function's object */
Optional<Function> Evaluator::dynamic_overrider(Expression call, Function f,
                                                ConstantAddress &object)
{
    Optional<DynamicType> type = dynamic_type(call, object);
    if (!type)
        return none_value;
    Class dynamic = type->of;
    /* ([abi:vtable-general]: the table is the one of the subobject at
       `offset`, that of the class that declares `f`) */
    uint64_t offset = type->offset;
    VirtualMember called{
        .function = f,
        .destructor = f.name().is_destructor(),
        .slot = f.vtable_slot(),
        .at = {.of = *f.object_class(), .in = none_value, .within = offset}};
    VirtualMember last = final_overrider(dynamic, called);
    Optional<Function> found = last.function;
    if (!found || last.at.in ||
        return_adjustment(*found, f).found.virtual_base) {
        (void)unsupported(call, "a virtual call of this function");
        return none_value;
    }
    object = object.moved(static_cast<uint32_t>(last.at.within - offset));
    return found;
}

/* [expr.mptr.oper]/6: the member function (object.*pointer)() calls, and
   the object it is called for */
Optional<Function> Evaluator::member_pointer_callee(Expression call,
                                                    ConstantAddress &object)
{
    Expression access = call.callee();
    Evaluated designated = locate(access.left());
    if (!designated)
        return none_value;
    Evaluated pointer = prvalue(access.right());
    if (!pointer)
        return none_value;
    if (!pointer.value) {
        (void)stated(call, "'nullptr' evaluates to a null member pointer");
        return none_value;
    }
    Function f = *context.member_of_value(pointer.value).as_function();
    designated = related_object(access, designated.address(), pointer.value,
                                *f.scope().owner()->as_class());
    if (!designated)
        return none_value;
    object = designated.address();
    return f;
}

/* whether the left operand's evaluation has no effect the right one's could
   see, nor the other way round */
static bool order_free(Expression e)
{
    Expression left = e;
    if (e.kind() == ExpressionKind::MemberCall)
        left = e.object_pointer();
    else if (e.kind() == ExpressionKind::Call && !e.arguments().empty())
        left = *e.arguments().begin();
    else
        return false;
    for (;;) {
        switch (left.kind()) {
        case ExpressionKind::Name:
        case ExpressionKind::This:
            return true;
        case ExpressionKind::Member:
            left = left.object();
            break;
        case ExpressionKind::AddressOf:
        case ExpressionKind::Indirection:
        case ExpressionKind::LvalueToRvalue:
            left = left.operand();
            break;
        default:
            return false;
        }
    }
}

/* [expr.ass]/1, where the order shows */
static bool right_first(Expression e)
{
    return e.right_first() && !order_free(e);
}

/* [expr.call], [expr.const] */
Evaluated Evaluator::call(Expression e, ConstantAddress into)
{
    Optional<Function> f;
    /* what a virtual call names, whose return type its value has */
    Optional<Function> named;
    ConstantAddress object;
    if (e.kind() == ExpressionKind::IndirectCall && folding())
        return violated(Violation::None, e);
    if (e.kind() == ExpressionKind::IndirectCall &&
        e.callee().kind() == ExpressionKind::MemberPointerAccess) {
        f = member_pointer_callee(e, object);
        if (!f)
            return {};
        if (f->is_virtual()) {
            named = f;
            f = dynamic_overrider(e, *f, object);
        }
        if (!f)
            return {};
    } else if (e.kind() == ExpressionKind::IndirectCall) {
        Evaluated callee = prvalue(e.callee());
        if (!callee)
            return callee;
        if (callee.address().is_null())
            return stated(e, "'nullptr' evaluates to a null function pointer");
        if (callee.address().base() != Base::Function)
            return unsupported(e, "a call through this pointer");
        f = context.declaration(callee.address().declaration()).as_function();
        /* [expr.call]/6: "Calling a function through an expression whose
           function type is not call-compatible with the type of the called
           function's definition results in undefined behavior" */
        auto through = e.callee().type().as_pointer();
        auto called = context.type_of(*f).as_function_type();
        auto as = Optional<FunctionType>();
        if (through)
            as = through->pointee().as_function_type();
        if (as && called &&
            !(context.pointer_to_throwing(*as) ==
              context.pointer_to_throwing(*called)))
            return violated(Violation::None, e);
    } else {
        f = e.called();
        if (f->builtin() != BuiltinId::None)
            return builtin_call(e, f->builtin());
        if (e.kind() == ExpressionKind::Call && f->name().is_allocation() &&
            f->scope().is_global())
            if (Optional<Evaluated> allocated = replaced_allocation(e, *f))
                return *allocated;
    }
    /* (lowering calls what the program calls; only a constant
       initialization asks a call's value) */
    if (folding())
        return violated(Violation::None, e);
    /* [expr.ass]/1: "The right operand is sequenced before the left
       operand" */
    Optional<uint32_t> bound;
    if (e.kind() == ExpressionKind::MemberCall && right_first(e) &&
        f->constexpr_kind() != ConstexprKind::None) {
        bound = memory.top();
        if (!bind_parameters(e, *f))
            return {};
    }
    if (e.kind() == ExpressionKind::MemberCall) {
        Evaluated pointer = prvalue(e.object_pointer());
        if (!pointer)
            return pointer;
        object = pointer.address();
        if (!callable(e, object))
            return {};
        if (f->is_virtual()) {
            named = f;
            f = dynamic_overrider(e, *f, object);
            if (!f)
                return {};
        }
    }
    Evaluated result = invoke(e, *f, object, into, true, bound);
    if (!result || !named || result.address().is_null())
        return result;
    /* [class.virtual]/10: "the value returned ... is converted to the type
       returned by the overridden function" */
    auto offset = constant_return_offset(*f, *named);
    if (!offset)
        return unsupported(e, "a covariant return of a repeated base class");
    if (!*offset)
        return result;
    return value(result.address().moved(static_cast<uint32_t>(*offset)));
}

/* [class.mfct.non-static]/2, [basic.life]/6: a non-static member function is
   called for an object that is there */
bool Evaluator::callable(Expression call, ConstantAddress object)
{
    if (object.is_null())
        return static_cast<bool>(
            stated(call, "member call on dereferenced null pointer is not "
                         "allowed in a constant expression"));
    if (object.is_past_end())
        return static_cast<bool>(
            stated(call, "member call on dereferenced one-past-the-end "
                         "pointer is not allowed in a constant expression"));
    if (object.base() == Base::Object && !memory.find(object.number()))
        return static_cast<bool>(
            outside_lifetime(object, call, ObjectAccess::MemberCall));
    Expression named = call.object_pointer();
    if (named.kind() == ExpressionKind::AddressOf &&
        not_begun(named.operand(), object))
        return static_cast<bool>(
            outside_lifetime(object, call, ObjectAccess::MemberCall));
    return named.kind() != ExpressionKind::AddressOf ||
           in_active_member(named.operand(), object, ObjectAccess::MemberCall);
}

/* [class.base.init]/13.3: "non-static data members are initialized in the
   order they were declared in the class definition": whether `glvalue`, at
   `at`, is a member after the one whose initializer is evaluated */
bool Evaluator::not_begun(Expression glvalue, ConstantAddress at) const
{
    if (!beginning || glvalue.kind() != ExpressionKind::Member)
        return false;
    auto member = glvalue.declaration()->as_data_member();
    if (!member)
        return false;
    bool begun = true, later = false;
    for (Declaration d : beginning->of.members()) {
        later = later || (!begun && d.index() == member->index());
        if (d.index() == beginning->member)
            begun = false;
    }
    return later && at.same_place(beginning->object.moved(
                        static_cast<uint32_t>(member->offset())));
}

/* [expr.call]/7: each parameter initialized with its argument, then each
   a variable of the function parameter scope, in order
   ([basic.scope.param]/1): unnamed until all are, since an argument may be
   the caller's variable of the same declaration */
bool Evaluator::bind_parameters(Expression call, Function f)
{
    ParameterList parameters = f.definition_parameters();
    Expression::Arguments passed = call.arguments();
    auto parameter = parameters.begin();
    /* (an assignment's operator function: of two operands) */
    if (passed.size() == 2 && parameters.size() == 2 && right_first(call)) {
        Parameter left = *parameter;
        ++parameter;
        return bind_parameter(call, *parameter, *std::next(passed.begin())) &&
               bind_parameter(call, left, *passed.begin());
    }
    bool bound = true;
    for (Expression argument : passed) {
        if (parameter == parameters.end()) {
            /* (through an ellipsis: evaluated, and no va_arg reads it in a
               constant expression) */
            if (!discard(argument))
                return false;
            continue;
        }
        if (!bind_parameter(call, *parameter, argument)) {
            if (!overlooked())
                return false;
            bound = false;
        }
        ++parameter;
    }
    return bound;
}

/* [expr.call], [dcl.init] */
bool Evaluator::bind_parameter(Expression call, const Parameter &parameter,
                               Expression argument)
{
    Type type = parameter.type;
    Evaluated made = make(argument.where(), type);
    /* [class.inhctor.init]/1: the parameter is the object forwarded */
    if (made && argument.kind() == ExpressionKind::Forwarded) {
        Evaluated object = locate(argument.operand());
        if (!object)
            return false;
        memory[*memory.find(made.address().number())].alias = object.address();
        return true;
    }
    if (!made)
        return false;
    if (type.as_reference()) {
        /* ([impl.clang]: a parameter may refer to what is one past the end,
           which a variable or a member may not) */
        Evaluated bound = locate(argument, false);
        if (!bound || !store(argument, made.address(), type, bound.constant()))
            return false;
    } else if (!initialize(made.address(), type, argument)) {
        return false;
    }
    /* (a call of a nonnull function) */
    if (parameter.null_argument >= NullArgument::Named && type.as_pointer()) {
        if (!memory.address_at(view(made.address())->bytes))
            return static_cast<bool>(
                stated(call, "null passed to a callee that requires a "
                             "non-null argument"));
    }
    seal(made.address(), type);
    destroyed_later(made.address(), type);
    return true;
}

/* [expr.call], [dcl.constexpr] */
Evaluated Evaluator::invoke(Expression call, Function f, ConstantAddress object,
                            ConstantAddress into, bool arguments,
                            Optional<uint32_t> bound)
{
    /* [expr.const]/5.2: "an invocation of a non-constexpr function" */
    if (f.constexpr_kind() == ConstexprKind::None) {
        /* ([impl.clang]: an argument that is not known comes first) */
        if (defining && depth == 1 && arguments && !bound &&
            call.kind() != ExpressionKind::Construct &&
            !bind_parameters(call, f))
            return {};
        return violated(Violation::NonConstexprCall, call, f);
    }
    if (context.body_waits(f) && context.define_function)
        (void)(*context.define_function)(context, f);
    auto body = f.body();
    if (!body) {
        /* (a lambda's conversion function is defined when it is needed) */
        auto of = f.object_class();
        bool instantiates = f.specialization() || f.instantiated_from() ||
                            (of && of->is_closure());
        Checked made = done;
        if (instantiates && !folding() && context.define_function)
            made = (*context.define_function)(context, f);
        body = f.body();
        bool refused = !made && made.failure().why == Failure::Unsupported;
        if (!body &&
            (refused || (f.is_defaulted() && !f.is_comparison_reported()) ||
             (instantiates && folding())))
            return unsupported(call, "the constant evaluation of an "
                                     "uninstantiated function");
        /* /5.3: "an invocation of an undefined constexpr function" */
        if (!body) {
            f.tell_undefined_asked();
            return violated(Violation::UndefinedFunction, call, f);
        }
        /* [temp.point]/1, /7: a specialization a non-template function
           names before the template's definition ([impl.clang]: clang 23
           instantiates it at the end of the translation unit alone, and
           has the call undefined here).  The destruction of a parameter is
           where the function is called, in another function perhaps */
        if (frame.function && !frame.function->specialization() &&
            !frame.function->instantiated_from() &&
            SourceReader::precedes(frame.function->where(), call.where()) &&
            SourceReader::precedes(call.where(), body->where()))
            return violated(Violation::UndefinedFunction, call, f);
    }
    if (depth == depth_limit)
        return violated(Violation::DepthExceeded, call);
    /* (a step is a call or a statement) */
    if (++steps > step_limit)
        return out_of_steps();
    uint32_t first = memory.top();
    if (bound)
        first = *bound;
    ParameterList parameters = f.definition_parameters();
    uint32_t given = 0;
    if (arguments) {
        if (!bound && !bind_parameters(call, f))
            return {};
        given = std::min(call.arguments().size(), parameters.size());
    }
    if (given < parameters.size())
        return unsupported(call, "a call with these arguments");
    /* (an argument's temporaries, which live until the call's
       full-expression ends, are between the parameters) */
    bool temporaries = memory.top() != first + given;
    bool reversed = given == 2 && right_first(call);
    /* (the first parameter is then the last made) */
    uint32_t step = 1;
    if (reversed)
        step = ~0U;
    if (given) {
        Scope::Members variable = f.parameter_scope()->begin();
        uint32_t at = first;
        if (reversed)
            at = memory.top() - 1;
        for (Parameter declared : parameters) {
            while (memory[at].temporary)
                at += step;
            if (declared.name) {
                memory.name(at, (*variable).index());
                ++variable;
            }
            at += step;
        }
    }
    /* ([impl.clang]: a definition's evaluation makes no call) */
    if (defining && depth == 1)
        return violated(Violation::None, call);
    Flow flow;
    {
        Frame inner{.base = first,
                    .object = object,
                    .result = into,
                    .call = call,
                    .function = f,
                    .returns_reference =
                        static_cast<bool>(f.return_type().as_reference())};
        Restore<Frame> caller(frame, inner);
        Deeper deeper(depth);
        Restore<Optional<Type>> allocator(allocating);
        if (begins_allocation(f) && f.name() == context.name_of("allocate"))
            allocating = f.return_type().as_pointer()->pointee();
        else if (begins_allocation(f))
            allocating = (*f.parameters().begin()).type.as_pointer()->pointee();
        Restore<Optional<Assignment>> assignment(assigning, none_value);
        uint32_t mark = memory.top();
        bool constructs = f.is_constructor() || f.name().is_destructor();
        if (constructs)
            constructing.append({.object = object, .of = *f.object_class()});
        if (f.is_constructor() &&
            (!default_members(object, *f.object_class(), f, call) ||
             !end_full_expression(mark, call)))
            flow = failed();
        else
            flow = execute(*body);
        if (constructs)
            constructing.resize(constructing.size() - 1);
        if (flow.jump == Jump::Failed && failure.violation != Violation::None) {
            /* (with temporaries between them, they are not in a row) */
            uint32_t shown = given;
            if (temporaries || reversed)
                shown = 0;
            failed_in(call, f, first, shown);
            trace[trace.size() - 1].spelled &= !temporaries && !reversed;
        }
        if (!temporaries)
            flow = leave(first, flow);
        else if (f.is_constructor() && flow.jump != Jump::Failed &&
                 !end_kept_temporaries(mark, call))
            flow = failed();
    }
    if (temporaries && flow.jump != Jump::Failed)
        for (uint32_t i = memory.top(); i-- > first;) {
            if (memory[i].temporary)
                continue;
            if (!still_there(i))
                return {};
            if (memory[i].destroyed) {
                memory[i].destroyed = false;
                memory[i].read_only = false;
                if (!destroy(memory.address(i),
                             context.bound_type(memory[i].block.type), call))
                    return {};
            }
            /* (of what is left, none is a parameter) */
            memory[i].temporary = true;
            memory.end(i);
            memory.unname(i);
        }
    if (flow.jump == Jump::Failed)
        return {};
    if (flow.jump != Jump::Return && !f.is_constructor() &&
        !f.return_type().is_void() && !f.name().is_destructor())
        return stated(call, "control reached end of constexpr function");
    return valued(flow.value);
}

} // namespace cplusplus::sema2

} // extern "C++"
