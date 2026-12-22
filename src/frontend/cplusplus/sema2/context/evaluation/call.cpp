/*
 * call.cpp: the evaluation of a call of a constexpr function
 * (evaluator.h): its arguments in objects of its parameters, then its
 * body.
 */
#include "evaluator.h"
#include "../overriders.h"

namespace cplusplus::sema2
{

/* [class.virtual]/2: the final overrider of `f` in the dynamic type of
   `object`, which becomes that function's object */
Optional<Function> Evaluator::dynamic_overrider(Expression call, Function f,
                                                ConstantAddress &object)
{
    Optional<ConstantView> in = view(object);
    if (object.base() == Base::Variable) {
        Variable variable =
            *context.declaration(object.declaration()).as_variable();
        Evaluated known = variable_value(call, variable);
        if (!known)
            return none_value;
        in = memory.kept(static_cast<uint32_t>(known.value));
    }
    uint64_t bits = 0;
    if (in && object.offset() + sizeof bits <= in->size &&
        in->mask[object.offset()])
        memcpy(&bits, in->bytes + object.offset(), sizeof bits);
    ConstantAddress table = ConstantAddress::from_value(bits);
    if (table.base() != Base::VirtualTable) {
        (void)violated(Violation::OutsideLifetime, call);
        return none_value;
    }
    Class dynamic = *context.declaration(table.declaration()).as_class();
    /* ([abi:vtable-general]: the table is the one of the subobject at
       `offset`, that of the class that declares `f`) */
    uint64_t offset = table.offset();
    VirtualMember called{
        .function = f,
        .destructor = f.name().is_destructor(),
        .slot = f.vtable_slot(),
        .at = {.of = *f.object_class(), .in = none_value, .within = offset}};
    VirtualMember last = final_overrider(dynamic, called);
    Optional<Function> found = last.function;
    if (!found || last.at.in || return_adjustment(*found, f).needed) {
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
    designated = member_object(access, designated.address(),
                               *f.scope().owner()->as_class());
    if (!designated)
        return none_value;
    object = designated.address();
    return f;
}

/* (the call's order is left to right here) */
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

Evaluated Evaluator::call(Expression e, ConstantAddress into)
{
    Optional<Function> f;
    ConstantAddress object;
    if (e.kind() == ExpressionKind::IndirectCall && folding())
        return violated(Violation::None, e);
    if (e.kind() == ExpressionKind::IndirectCall &&
        e.callee().kind() == ExpressionKind::MemberPointerAccess) {
        f = member_pointer_callee(e, object);
        if (!f)
            return {};
        if (f->is_virtual())
            f = dynamic_overrider(e, *f, object);
        if (!f)
            return {};
    } else if (e.right_first() && !order_free(e)) {
        return unsupported(e, "an assignment operator's operands with side "
                              "effects");
    } else if (e.kind() == ExpressionKind::IndirectCall) {
        Evaluated callee = prvalue(e.callee());
        if (!callee)
            return callee;
        if (callee.address().is_null())
            return stated(e, "'nullptr' evaluates to a null function pointer");
        if (callee.address().base() != Base::Function)
            return unsupported(e, "a call through this pointer");
        f = context.declaration(callee.address().declaration()).as_function();
    } else {
        f = e.called();
        if (f->builtin() != BuiltinId::None)
            return builtin_call(e, f->builtin());
    }
    /* (lowering calls what the program calls; only a constant
       initialization asks a call's value) */
    if (folding())
        return violated(Violation::None, e);
    if (e.kind() == ExpressionKind::MemberCall) {
        Evaluated pointer = prvalue(e.object_pointer());
        if (!pointer)
            return pointer;
        object = pointer.address();
        if (object.is_null())
            return stated(e, "member call on dereferenced null pointer is not "
                             "allowed in a constant expression");
        if (object.is_past_end())
            return stated(e, "member call on dereferenced one-past-the-end "
                             "pointer is not allowed in a constant "
                             "expression");
        if (object.base() == Base::Object && !memory.find(object.number()))
            return violated(Violation::OutsideLifetime, e);
        if (f->is_virtual()) {
            f = dynamic_overrider(e, *f, object);
            if (!f)
                return {};
        }
    }
    return invoke(e, *f, object, into, true);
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
    for (Expression argument : passed) {
        if (parameter == parameters.end()) {
            /* (through an ellipsis: evaluated, and no va_arg reads it in a
               constant expression) */
            if (!discard(argument))
                return false;
            continue;
        }
        Type type = (*parameter).type;
        Evaluated made = make(argument.where(), type);
        if (!made || !initialize(made.address(), type, argument))
            return false;
        /* (a call of a nonnull function) */
        if (f.is_nonnull() && type.as_pointer()) {
            uint64_t given = 0;
            memcpy(&given, view(made.address())->bytes, sizeof given);
            if (!given)
                return static_cast<bool>(
                    stated(call, "null passed to a callee that requires a "
                                 "non-null argument"));
        }
        seal(made.address(), type);
        destroyed_later(made.address(), type);
        ++parameter;
    }
    return true;
}

Evaluated Evaluator::invoke(Expression call, Function f, ConstantAddress object,
                            ConstantAddress into, bool arguments)
{
    /* [expr.const]/5.2: "an invocation of a non-constexpr function" */
    if (f.constexpr_kind() == ConstexprKind::None)
        return violated(Violation::NonConstexprCall, call, f);
    auto body = f.body();
    if (!body) {
        bool instantiates = f.specialization() || f.instantiated_from();
        Checked made = done;
        if (instantiates && !folding() && context.define_function)
            made = (*context.define_function)(context, f);
        body = f.body();
        bool refused = !made && made.failure().why == Failure::Unsupported;
        if (!body &&
            (refused || f.is_defaulted() || (instantiates && folding())))
            return unsupported(call, "the constant evaluation of an "
                                     "uninstantiated function");
        /* /5.3: "an invocation of an undefined constexpr function" */
        if (!body)
            return violated(Violation::UndefinedFunction, call, f);
        /* [temp.point]/1, /7: a specialization a non-template function
           names before the template's definition ([impl.clang]: clang 23
           instantiates it at the end of the translation unit alone, and
           has the call undefined here; later versions do not) */
        if (frame.function && !frame.function->specialization() &&
            !frame.function->instantiated_from() &&
            SourceReader::precedes(call.where(), body->where()))
            return unsupported(call.where(), "temp.point",
                               "a specialization used before its template's "
                               "definition");
    }
    if (depth == depth_limit)
        return violated(Violation::DepthExceeded, call);
    /* (a step is a call or a statement) */
    if (++steps > step_limit)
        return out_of_steps();
    uint32_t first = memory.top();
    ParameterList parameters = f.definition_parameters();
    uint32_t given = 0;
    if (arguments) {
        if (!bind_parameters(call, f))
            return {};
        given = std::min(call.arguments().size(), parameters.size());
    }
    if (given < parameters.size())
        return unsupported(call, "a call with these arguments");
    /* (an argument's temporaries, which live until the call's
       full-expression ends, are between the parameters) */
    bool temporaries = memory.top() != first + given;
    if (given) {
        Scope::Members variable = f.parameter_scope()->begin();
        uint32_t at = first;
        for (Parameter declared : parameters) {
            while (memory[at].temporary)
                at++;
            if (declared.name) {
                memory.name(at, (*variable).index());
                ++variable;
            }
            at++;
        }
    }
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
        Restore<uint32_t> deeper(depth, depth + 1);
        Restore<Optional<Assignment>> assignment(assigning, none_value);
        uint32_t mark = memory.top();
        if (f.is_constructor() &&
            (!default_members(object, *f.object_class(), f, call) ||
             !end_full_expression(mark, call)))
            flow = failed();
        else
            flow = execute(*body);
        if (flow.jump == Jump::Failed && failure.violation != Violation::None) {
            /* (with temporaries between them, they are not in a row) */
            uint32_t shown = given;
            if (temporaries)
                shown = 0;
            failed_in(call, f, first, shown);
            trace[trace.size() - 1].spelled &= !temporaries;
        }
        if (!temporaries)
            flow = leave(first, flow);
    }
    if (temporaries && flow.jump != Jump::Failed)
        for (uint32_t i = memory.top(); i-- > first;) {
            if (memory[i].temporary)
                continue;
            if (memory[i].destroyed) {
                memory[i].destroyed = false;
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
    return value(flow.value);
}

} // namespace cplusplus::sema2
