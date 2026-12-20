/*
 * lowering.cpp: sema2's model to VIR and the back end's symbols.
 */
#include "lowering.h"
#include "mangling.h"

namespace cplusplus::sema2
{

using codegen::gen::FunctionBuilder;
using codegen::gen::Scalar;
using codegen::gen::Value;

void Lowering::translation_unit()
{
    /* (the analysis is done: every declaration is made) */
    symbols.resize_zeroed(context.next_declaration());
    scope(context.global_scope());
}

/* the members of a namespace's region, those of the namespaces among them
   in turn */
void Lowering::scope(Scope region)
{
    for (Declaration d : region) {
        if (auto f = d.as_function())
            function(*f);
        else if (auto v = d.as_variable())
            variable(*v);
        else if (auto n = d.as_namespace())
            scope(n->members());
    }
}

/* [dcl.fct.def.general]: a defined function's symbol and body; a function
   only declared needs no symbol until a call names it */
void Lowering::function(Function f)
{
    auto body = f.body();
    if (!body)
        return;
    /* [dcl.constexpr]/1: a constexpr or consteval function is inline, its
       definition emitted only where it is used ([dcl.inline]); nothing
       calls one yet */
    if (f.constexpr_kind() != ConstexprKind::None)
        return;
    /* [dcl.fct]: int or void results (the function types lowered so far) */
    Type returns = f.return_type();
    if (!returns.is_int() && !returns.is_void()) {
        context.not_yet(f.where(), "abi:calls",
                        "lowering a function of this return type");
        return;
    }
    /* [abi:mangle.function-type]: a compound parameter type is mangled
       with its substitutions (T14), before which the function is not
       named */
    for (Parameter parameter : f.definition_parameters())
        if (parameter.type.form() == TypeForm::Compound) {
            context.not_yet(parameter.where, "abi:mangling-type",
                            "lowering a function with a parameter of "
                            "compound type");
            return;
        }
    Symbol symbol = function_symbol(f);
    codegen::gen::Signature signature;
    if (returns.is_int())
        signature.result(Scalar::I32);
    /* the parameters are passed as the signature says when all are int;
       of another function, a body may not read one (refused there) */
    ParameterList parameters = f.definition_parameters();
    bool int_parameters = !parameters.variadic();
    for (Parameter parameter : parameters)
        int_parameters = int_parameters && parameter.type.is_int();
    if (int_parameters)
        for (Parameter parameter : parameters) {
            (void)parameter;
            signature.parameter(Scalar::I32);
        }
    vir::Function built{};
    FunctionBuilder b(&built, back_end.target(), symbol.reference(), signature,
                      back_end.windows());
    locals.clear();
    locals.resize_zeroed(context.next_declaration());
    lowered = f;
    static_locals.resize(0);
    failed = false;
    if (int_parameters)
        parameter_slots(f, b);
    statement(*body, b);
    if (failed)
        return;
    /* [basic.start.main]/5: "If control flows off the end of the
       compound-statement of main, the effect is equivalent to a return with
       operand 0"; [stmt.return]/2: "Otherwise, flowing off the end of a
       function other than main or a coroutine results in undefined
       behavior": a trap there */
    if (!b.is_terminated()) {
        /* [stmt.return]/2: "Flowing off the end of a ... non-coroutine
           function with a cv void return type is equivalent to a return
           with no operand." */
        if (returns.is_void())
            b.return_void();
        else if (f.is_main())
            b.return_value(
                b.to_piece(b.integer(vir::Type::I32, 0), Scalar::I32));
        else
            b.trap();
    }
    if (!b.finish()) {
        context.not_yet(f.where(), "implimits", "a function past a VIR limit");
        return;
    }
    codegen::gen::NamedBlocks named;
    b.take_named_blocks(named);
    back_end.function_body(symbol, built, named);
}

/* [basic.scope.param]/1: each named parameter is a variable of the
   function parameter scope, in order: its incoming value stored in its
   own slot (every parameter is read before any other instruction) */
void Lowering::parameter_slots(Function f, FunctionBuilder &b)
{
    OwnedArray<Value> incoming;
    uint32_t group = 0;
    for (Parameter parameter : f.definition_parameters()) {
        (void)parameter;
        incoming.append(b.parameter(group++, Scalar::I32));
    }
    /* (the named parameters' variables, in the order of the list) */
    Scope::Members variable = f.parameter_scope()->begin();
    uint32_t at = 0;
    for (Parameter parameter : f.definition_parameters()) {
        Value piece = incoming[at++];
        if (!parameter.name)
            continue;
        Value slot = local_slot(*(*variable).as_variable(), b);
        b.store({.address = slot, .scalar = Scalar::I32, .align = 4},
                b.from_piece(piece, Scalar::I32));
        ++variable;
    }
}

/* a slot of the frame for a local int variable */
Value Lowering::local_slot(Variable v, FunctionBuilder &b)
{
    Value slot = b.slot(4, 4);
    locals[v.index()] = slot;
    return slot;
}

/* [basic.start.static]/2: an int with a constant initializer, or none
   (zero-initialized) */
void Lowering::variable(Variable v)
{
    /* [dcl.constexpr]/10: a constexpr variable is const, so of internal
       linkage ([basic.link]/3.2): its uses are its value (constant()), it
       needs no object */
    if (v.is_constexpr())
        return;
    /* [dcl.pre]/11: an extern declaration defines nothing (its symbol is
       made when it is read) */
    if (!v.is_defined())
        return;
    if (!v.type().is_int()) {
        context.not_yet(v.where(), "basic.start.static",
                        "lowering a variable of this type");
        return;
    }
    int32_t value = 0;
    if (auto initializer = v.initializer()) {
        auto known = constant(*initializer);
        if (!known) {
            context.not_yet(v.where(), "basic.start.dynamic",
                            "a dynamic initialization");
            return;
        }
        value = static_cast<int32_t>(*known);
    }
    OwnedBuffer name;
    Mangler(context, name.get()).symbol(v);
    Symbol symbol = back_end.defined_int(name.data(), name.size(), value,
                                         v.has_internal_linkage());
    symbols[v.index()] = symbol;
}

/* [expr.const]/11: the value of a constant expression of the model: a
   literal, or a constexpr variable's value (none for another) */
Optional<int64_t> Lowering::constant(Expression e)
{
    switch (e.kind()) {
    case ExpressionKind::Literal:
        return static_cast<int64_t>(e.value());
    case ExpressionKind::LvalueToRvalue: {
        /* (a call's lvalue, of a function returning a reference, is no
           constant: [expr.const]/5.2) */
        if (e.operand().kind() != ExpressionKind::Name)
            return none_value;
        auto variable = e.operand().named().as_variable();
        if (!variable->is_constexpr())
            return none_value;
        return constant(*variable->initializer());
    }
    case ExpressionKind::Name:
    case ExpressionKind::Call:
    case ExpressionKind::Conversion:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
        return none_value;
    }
    return none_value;
}

void Lowering::statement(Statement s, FunctionBuilder &b)
{
    /* (what follows a jump is not reached: not built) */
    if (b.is_terminated() || failed)
        return;
    switch (s.kind()) {
    case StatementKind::Compound:
        for (Statement inner : s.statements())
            statement(inner, b);
        return;
    /* [stmt.dcl]/2: "Variables with automatic storage duration are
       initialized each time their declaration-statement is executed" */
    case StatementKind::Declaration:
        for (Variable v : s.variables())
            local_variable(v, b);
        return;
    /* [stmt.expr]/1: the expression is evaluated for its effects */
    case StatementKind::Expression:
        if (auto operand = s.operand())
            discarded(*operand, b);
        return;
    case StatementKind::Return: {
        /* [stmt.return]/2: the operand copy-initializes the result; one of
           type void is evaluated, then the function returns */
        auto operand = s.operand();
        if (!operand) {
            b.return_void();
            return;
        }
        if (operand->type().is_void()) {
            discarded(*operand, b);
            if (!failed)
                b.return_void();
            return;
        }
        Value value = expression(*operand, b);
        if (!failed)
            b.return_value(b.to_piece(value, Scalar::I32));
        return;
    }
    }
}

/* [basic.stc.auto]: a local variable's object, a slot; an int alone so
   far (an object of class type is not read: no copy yet) */
void Lowering::local_variable(Variable v, FunctionBuilder &b)
{
    if (v.type().as_class())
        return;
    if (!v.type().is_int()) {
        refuse(v.where(), "basic.stc.auto", "lowering a local of this type");
        return;
    }
    if (v.storage_duration() == StorageDuration::Static) {
        static_local(v);
        return;
    }
    Value slot = local_slot(v, b);
    /* [dcl.init]/12: no initializer, an indeterminate value */
    if (auto initializer = v.initializer())
        b.store({.address = slot, .scalar = Scalar::I32, .align = 4},
                expression(*initializer, b));
}

/* [expr.context]/2: a discarded-value expression: a call's effects (a
   non-volatile glvalue is not read) */
void Lowering::discarded(Expression e, FunctionBuilder &b)
{
    if (e.kind() == ExpressionKind::Call)
        call(e, b);
}

/* [expr.call]: a call of a function whose parameters are all int, and
   whose result is int or void: the result's value, if it has one */
Value Lowering::call(Expression e, FunctionBuilder &b)
{
    Function f = e.called();
    /* (a constexpr function's definition is not emitted yet) */
    if (f.constexpr_kind() != ConstexprKind::None) {
        refuse(e.where(), "dcl.constexpr", "a call of a constexpr function");
        return b.integer(vir::Type::I32, 0);
    }
    Type returns = f.return_type();
    bool int_parameters = !f.parameters().variadic();
    for (Parameter parameter : f.parameters())
        int_parameters = int_parameters && parameter.type.is_int();
    if (!int_parameters || !(returns.is_int() || returns.is_void())) {
        refuse(e.where(), "abi:calls", "lowering a call of this signature");
        return b.integer(vir::Type::I32, 0);
    }
    codegen::gen::Signature signature;
    if (returns.is_int())
        signature.result(Scalar::I32);
    OwnedArray<Value> arguments;
    /* [expr.call]/8: "the initialization and destruction of each parameter
       occurs within the context of the calling function" (their order is
       unspecified: left to right here) */
    for (Expression argument : e.arguments()) {
        signature.parameter(Scalar::I32);
        arguments.append(b.to_piece(expression(argument, b), Scalar::I32));
    }
    Value callee = b.symbol_address(function_symbol(f).reference());
    Value result = b.call(callee, signature, arguments.data(), arguments.size(),
                          Scalar::I32, returns.is_int());
    if (!returns.is_int())
        return b.integer(vir::Type::I32, 0);
    return b.from_piece(result, Scalar::I32);
}

/* [basic.link]: a function's symbol, made at its first use: defined in
   this translation unit, or another's */
Symbol Lowering::function_symbol(Function f)
{
    if (auto made = symbols[f.index()])
        return *made;
    OwnedBuffer name;
    Mangler(context, name.get()).symbol(f);
    Symbol made = back_end.declared_function(name.data(), name.size());
    if (f.body())
        made = back_end.defined_function(name.data(), name.size(),
                                         f.has_internal_linkage());
    symbols[f.index()] = made;
    return made;
}

/* a variable of static storage duration's symbol: made by variable() or
   static_local(), or, of an extern declaration, at its first read; none
   for another variable */
Optional<Symbol> Lowering::variable_symbol(Variable v)
{
    if (auto made = symbols[v.index()])
        return made;
    if (v.storage_duration() != StorageDuration::Static || v.is_defined())
        return none_value;
    OwnedBuffer name;
    Mangler(context, name.get()).symbol(v);
    Symbol declared = back_end.declared_int(name.data(), name.size());
    symbols[v.index()] = declared;
    return declared;
}

/* [stmt.dcl]/3: a block variable of static storage duration "is
   initialized the first time control passes through its declaration"; a
   constant initialization ([basic.start.static]/2) is done before, so it
   needs no guard.  Its object is local to the object file (no linkage:
   [basic.link]/2.3) */
void Lowering::static_local(Variable v)
{
    int32_t value = 0;
    if (auto initializer = v.initializer()) {
        auto known = constant(*initializer);
        if (!known) {
            refuse(v.where(), "stmt.dcl",
                   "a static local's dynamic initialization");
            return;
        }
        value = static_cast<int32_t>(*known);
    }
    /* [abi:mangling-scope]: the static locals of its name before it in
       the function */
    uint32_t earlier = 0;
    for (Name seen : static_locals)
        if (seen == v.name())
            earlier++;
    static_locals.append(v.name());
    OwnedBuffer name;
    Mangler(context, name.get()).local_symbol(*lowered, v, earlier);
    symbols[v.index()] =
        back_end.static_local_int(name.data(), name.size(), value);
}

/* a prvalue of type int */
Value Lowering::expression(Expression e, FunctionBuilder &b)
{
    if (auto known = constant(e))
        return b.integer(vir::Type::I32, *known);
    if (e.kind() == ExpressionKind::Call)
        return call(e, b);
    if (e.kind() == ExpressionKind::Conversion ||
        e.kind() == ExpressionKind::AddressOf) {
        refuse(e.where(), "conv", "lowering a pointer value");
        return b.integer(vir::Type::I32, 0);
    }
    if (e.operand().kind() == ExpressionKind::Indirection) {
        refuse(e.where(), "expr.unary.op", "reading through a pointer");
        return b.integer(vir::Type::I32, 0);
    }
    /* [conv.lval]/3.4: "the object indicated by the glvalue is read": a
       variable's, named (a call's lvalue, of a function returning a
       reference, and a reference's object are not lowered yet) */
    if (e.operand().kind() != ExpressionKind::Name) {
        refuse(e.where(), "dcl.ref", "reading through a reference");
        return b.integer(vir::Type::I32, 0);
    }
    auto variable = e.operand().named().as_variable();
    if (variable->type().as_reference()) {
        refuse(e.where(), "dcl.ref", "reading through a reference");
        return b.integer(vir::Type::I32, 0);
    }
    if (auto slot = locals[variable->index()])
        return b.load({.address = *slot, .scalar = Scalar::I32, .align = 4});
    if (auto symbol = variable_symbol(*variable))
        return b.load({.address = b.symbol_address(symbol->reference()),
                       .scalar = Scalar::I32,
                       .align = 4});
    refuse(e.where(), "abi:calls",
           "reading a parameter of a function whose parameters are not all "
           "int");
    return b.integer(vir::Type::I32, 0);
}

/* a refusal in a function's body: the function is not emitted */
void Lowering::refuse(Location at, const char *subclause, const char *what)
{
    context.not_yet(at, subclause, what);
    failed = true;
}

} // namespace cplusplus::sema2
