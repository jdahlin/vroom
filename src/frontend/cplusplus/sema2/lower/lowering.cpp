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
    /* [dcl.fct]: int() or void() (the function types lowered so far) */
    Type returns = f.return_type();
    if (!returns.is_int() && !returns.is_void()) {
        context.not_yet(f.where(), "abi:calls",
                        "lowering a function of this return type");
        return;
    }
    OwnedBuffer name;
    Mangler(context, name.get()).symbol(f);
    Symbol symbol = back_end.defined_function(name.data(), name.size());
    codegen::gen::Signature signature;
    if (returns.is_int())
        signature.result(Scalar::I32);
    vir::Function built{};
    FunctionBuilder b(&built, back_end.target(), symbol.reference(), signature,
                      back_end.windows());
    statement(*body, b);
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

/* [basic.start.static]/2: an int with a constant initializer, or none
   (zero-initialized) */
void Lowering::variable(Variable v)
{
    /* [dcl.constexpr]/10: a constexpr variable is const, so of internal
       linkage ([basic.link]/3.2): emitted only where it is used, and
       nothing uses one yet */
    if (v.is_constexpr())
        return;
    if (!v.type().is_int()) {
        context.not_yet(v.where(), "basic.start.static",
                        "lowering a variable of this type");
        return;
    }
    int32_t value = 0;
    if (auto initializer = v.initializer())
        value = static_cast<int32_t>(initializer->value());
    OwnedBuffer name;
    Mangler(context, name.get()).symbol(v);
    back_end.defined_int(name.data(), name.size(), value);
}

void Lowering::statement(Statement s, FunctionBuilder &b)
{
    /* (what follows a jump is not reached: not built) */
    if (b.is_terminated())
        return;
    switch (s.kind()) {
    case StatementKind::Compound:
        for (Statement inner : s.statements())
            statement(inner, b);
        return;
    /* [stmt.dcl]/2: "Variables with automatic storage duration are
       initialized each time their declaration-statement is executed":
       nothing reads one yet (no id-expression), and an initializer is a
       literal, of no effect */
    case StatementKind::Declaration:
        return;
    case StatementKind::Return:
        /* [stmt.return]/2: the operand copy-initializes the result */
        if (auto operand = s.operand())
            b.return_value(b.to_piece(expression(*operand, b), Scalar::I32));
        else
            b.return_void();
        return;
    }
}

Value Lowering::expression(Expression e, FunctionBuilder &b)
{
    /* [expr.prim.literal]: an int literal, a prvalue */
    return b.integer(vir::Type::I32, static_cast<int64_t>(e.value()));
}

} // namespace cplusplus::sema2
