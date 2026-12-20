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
            context.not_yet(n->where(), "abi:mangle.name",
                            "the symbols of a namespace's members");
    }
}

/* [dcl.fct.def.general]: a defined function's symbol and body; a function
   only declared needs no symbol until a call names it */
void Lowering::function(Function f)
{
    auto body = f.body();
    if (!body)
        return;
    OwnedBuffer name;
    Mangler(context, name.get()).symbol(f);
    Symbol symbol = back_end.defined_function(name.data(), name.size());
    /* [dcl.fct]: int() (the only function type so far) */
    codegen::gen::Signature signature;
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
        if (f.is_main())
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
        for (uint32_t i = 0; i < s.statement_count(); i++)
            statement(s.statement(i), b);
        return;
    case StatementKind::Return:
        /* [stmt.return]/2: the operand copy-initializes the result */
        b.return_value(b.to_piece(expression(*s.operand(), b), Scalar::I32));
        return;
    }
}

Value Lowering::expression(Expression e, FunctionBuilder &b)
{
    /* [expr.prim.literal]: an int literal, a prvalue */
    return b.integer(vir::Type::I32, static_cast<int64_t>(e.value()));
}

} // namespace cplusplus::sema2
