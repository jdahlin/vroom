/*
 * lowering.cpp: sema2's model to VIR and the back end's symbols.
 */
#include "lowering.h"
#include "mangling.h"

#include <array>
#include <bit>
#include <ranges>
#include <algorithm>

namespace cplusplus::sema2
{

using codegen::gen::FunctionBuilder;
using codegen::gen::Passing;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* [basic.types]: the scalar an object of `type` is held in: an integral
   type's by its width and signedness ([basic.fundamental]), a pointer,
   and a reference (its object's address, [abi:calls]); none for another
   type, not lowered yet */
Optional<Scalar> Lowering::scalar_of(Type type) const
{
    /* [basic.fundamental]/14: std::nullptr_t has a pointer's size */
    if (type.as_pointer() || type.as_reference() ||
        type.fundamental_type() == FundamentalType::StdNullptrT)
        return Scalar::Ptr;
    /* [abi:member-pointers]: a pointer to data member is a ptrdiff_t (one
       to a member function is no scalar: held_in_memory()) */
    if (auto pointer = type.as_member_pointer()) {
        if (pointer->to_function() || back_end.windows())
            return none_value;
        return Scalar::I64;
    }
    /* [basic.fundamental]/12: float and double are IEEE-754's binary32 and
       binary64 on the targets (long double is not lowered yet) */
    if (type.is_floating_point()) {
        if (type.representation() == FundamentalType::Float)
            return Scalar::F32;
        if (type.representation() == FundamentalType::Double)
            return Scalar::F64;
        return none_value;
    }
    /* [basic.fundamental]/10: an enumeration's values are its underlying
       type's, which its representation() is */
    if (!type.is_integral() && !type.is_enumeration())
        return none_value;
    FundamentalType which = type.representation();
    if (which == FundamentalType::Bool)
        return Scalar::Bool;
    bool is_signed = context.is_signed(which);
    switch (context.width(which)) {
    case 8:
        if (is_signed)
            return Scalar::I8;
        return Scalar::U8;
    case 16:
        if (is_signed)
            return Scalar::I16;
        return Scalar::U16;
    case 32:
        if (is_signed)
            return Scalar::I32;
        return Scalar::U32;
    case 64:
        if (is_signed)
            return Scalar::I64;
        return Scalar::U64;
    default:
        /* (__int128 and _BitInt: two registers or more, not lowered yet) */
        return none_value;
    }
}

/* a constant of the model (a float's or a double's: the bits of a double)
   in a register of the scalar's type */
static Value constant_value(Scalar scalar, int64_t value, FunctionBuilder &b)
{
    vir::Type type = codegen::gen::scalar_type(scalar);
    if (codegen::gen::scalar_is_float(scalar))
        return b.floating(type, std::bit_cast<double>(value));
    return b.integer(type, value);
}

/* a scalar's size and alignment in memory: an int's 4, a pointer's 8 (the
   LP64 targets) */
static uint32_t scalar_bytes(Scalar s)
{
    return codegen::gen::scalar_size(s);
}

/* [dcl.constexpr]/1: a constexpr function is inline, its definition emitted
   where it is used ([dcl.inline]/6) */
static bool defined_where_used(Function f)
{
    return f.is_inline() || f.constexpr_kind() != ConstexprKind::None;
}

/* [temp.inst]: `f`'s definition is made because it is used, in each unit
   that uses it ([abi:vague]) */
static bool implicitly_instantiated(Function f)
{
    return f.explicitly() == Explicitly::No &&
           (f.specialization() || f.instantiated_from());
}

/* [ext:gnu_attributes] gnu_inline ([impl.clang], of C++): the definition is
   for inlining alone, the function another unit's (one of internal linkage is
   this unit's all the same) */
static bool inlined_alone(Function f)
{
    return f.symbol_attributes().gnu_inline && !f.has_internal_linkage();
}

/* [dcl.constexpr]/1: "A function or static data member declared with the
   constexpr or consteval specifier is implicitly an inline function or
   variable" */
static bool is_inline_variable(Variable v)
{
    return v.is_inline() ||
           (v.is_constexpr() && v.scope().kind() == ScopeKind::Class);
}

void Lowering::translation_unit()
{
    /* (the analysis is done: every declaration is made) */
    symbols.resize_zeroed(context.next_declaration());
    /* (every variable's object first: a function's body may name one of
       a namespace declared after the function, [dcl.meaning]/1's
       out-of-line definition) */
    /* [temp.explicit]/2: an explicit instantiation definition's
       specializations, used or not (first: a use finds the symbol) */
    for (uint32_t i = 0; i < context.explicit_instantiation_count(); i++)
        if (auto f = context.explicit_instantiation(i).as_function())
            explicit_instantiation(*f);
    scope(context.global_scope(), false);
    explicit_specializations(false);
    scope(context.global_scope(), true);
    explicit_specializations(true);
    /* (a function lowered may use another inline one: the list grows as
       it is walked) */
    uint32_t next = 0;
    uint32_t next_implicit = 0;
    uint32_t next_deleting = 0;
    while (next < inline_used.size() ||
           next_implicit < implicit_members.size() ||
           next_deleting < deleting_bodies.size()) {
        if (next < inline_used.size()) {
            function(inline_used[next++]);
        } else if (next_deleting < deleting_bodies.size()) {
            DeletingBody body = deleting_bodies[next_deleting++];
            deleting_body(body);
        } else {
            /* (a copy: the body may append to the list) */
            ImplicitMember member = implicit_members[next_implicit++];
            implicit_member_body(member);
        }
    }
}

/* the members of the explicitly specialized classes, which are in no
   scope */
void Lowering::explicit_specializations(bool functions)
{
    for (uint32_t i = 0; i < context.explicit_instantiation_count(); i++) {
        if (auto c = context.explicit_instantiation(i).as_class())
            scope(c->members(), functions);
        auto v = context.explicit_instantiation(i).as_variable();
        if (v && !functions && !symbols[v->index()])
            variable(*v);
    }
}

/* [class.default.ctor]/4: "A default constructor that is defaulted and
   not defined as deleted is implicitly defined when it is odr-used";
   [class.dtor]/10: "A destructor that is defaulted and not defined as
   deleted is implicitly defined when it is odr-used"; each "an inline
   public member of its class" ([class.default.ctor]/1, [class.dtor]/2):
   weak, in each unit that uses it ([abi:vague]) */
Symbol Lowering::implicit_member(Class c, bool destructor)
{
    for (const ImplicitMember &made : implicit_members)
        if (made.of == c && made.destructor == destructor)
            return made.symbol;
    OwnedBuffer name;
    Mangler(context, name.get()).implicit_member_symbol(c, destructor);
    Symbol made = back_end.inline_function(name.data(), name.size());
    implicit_members.append(
        {.of = c, .destructor = destructor, .symbol = made});
    return made;
}

void Lowering::implicit_member_body(const ImplicitMember &member)
{
    AbiSignature abi;
    abi_signature(Type::fundamental(FundamentalType::Void), {}, false, true,
                  abi);
    vir::Function built{};
    popcount_instruction = back_end.has_popcount(member.symbol);
    FunctionBuilder b(&built, back_end.target(), member.symbol.reference(),
                      abi.signature, back_end.windows());
    locals.clear();
    locals.resize_zeroed(context.next_declaration());
    lowered = none_value;
    result_object = none_value;
    static_locals.resize(0);
    live.resize(0);
    failed = false;
    this_value = b.parameter(0, Scalar::Ptr);
    /* [class.cdtor]/4: the destructor's own class's virtual functions */
    if (member.destructor && member.of.is_polymorphic())
        store_vtable_pointer(member.of, *this_value, b);
    if (member.destructor)
        destroy_subobjects(member.of, *this_value, b);
    else
        initialize_subobjects(member.of, *this_value, none_value, b);
    if (failed)
        return;
    b.return_void();
    if (!b.finish()) {
        context.not_yet(member.of.where(), "implimits",
                        "a function past a VIR limit");
        return;
    }
    codegen::gen::NamedBlocks named;
    b.take_named_blocks(named);
    back_end.function_body(member.symbol, built, named);
}

void Lowering::scope(Scope region, bool functions)
{
    for (Declaration d : region) {
        if (auto f = d.as_function()) {
            /* (a specialization or a class template specialization's
               member: emitted where used, or as its explicit declaration
               says) */
            bool instantiated = f->specialization() || f->instantiated_from();
            if (!functions || instantiated || inlined_alone(*f))
                continue;
            SymbolAttributes asked = f->symbol_attributes();
            bool kept = asked.used || asked.constructor || asked.destructor;
            if (!defined_where_used(*f))
                function(*f);
            else if (f->body() && kept)
                function_symbol(*f);
        } else if (auto v = d.as_variable()) {
            /* of internal linkage, inline or instantiated: it gets an object
               where its address is used (variable_symbol()) */
            bool constant = v->is_constexpr() ||
                            v->constant_state() == ConstantState::Constant;
            bool where_used =
                v->has_internal_linkage() ||
                (constant && (is_inline_variable(*v) || v->specialization() ||
                              (v->instantiated_from() &&
                               v->explicitly() == Explicitly::No)));
            if (where_used && v->symbol_attributes().used)
                where_used = false;
            if (!functions && !where_used)
                variable(*v);
        } else if (auto n = d.as_namespace()) {
            scope(n->members(), functions);
        } else if (auto c = d.as_class()) {
            scope(c->members(), functions);
        }
    }
}

/* [dcl.fct.def.general]: a defined function's symbol and body; a function
   only declared needs no symbol until a call names it */
void Lowering::function(Function f, Optional<Symbol> as)
{
    auto body = f.body();
    if (!body)
        return;
    /* [expr.const]/13: an immediate function is only evaluated, never
       emitted */
    if (f.constexpr_kind() == ConstexprKind::Consteval)
        return;
    /* [dcl.fct]: a void result, a scalar's, or an object of class type
       ([abi:calls]); [class.this]/1: a member function's object pointer
       first.  The parameters are passed as the signature says when each is
       a scalar or an object of class type the target classifies; of
       another function, a body may not read one (refused there) */
    Type returns = f.return_type();
    ParameterList parameters = f.definition_parameters();
    OwnedArray<Type> parameter_types;
    for (Parameter parameter : parameters)
        parameter_types.append(parameter.type);
    bool member = static_cast<bool>(f.object_class());
    AbiSignature abi;
    abi_signature(returns, parameter_types, parameters.variadic(), member, abi);
    if (!abi.result_passed) {
        context.not_yet(f.where(), "abi:calls",
                        "lowering a function of this return type");
        return;
    }
    Symbol symbol = as.value_or(function_symbol(f));
    codegen::gen::Signature &signature = abi.signature;
    const Passed &result = abi.result;
    bool passed_parameters = abi.parameters_passed;
    const OwnedArray<Passed> &passed = abi.parameters;
    vir::Function built{};
    popcount_instruction = back_end.has_popcount(symbol);
    FunctionBuilder b(&built, back_end.target(), symbol.reference(), signature,
                      back_end.windows());
    locals.clear();
    locals.resize_zeroed(context.next_declaration());
    lowered = f;
    returned = result;
    result_object = none_value;
    static_locals.resize(0);
    live.resize(0);
    failed = false;
    this_value = none_value;
    /* (SPEC-vir.md 9.3: the sret pointer read first, with the parameters) */
    if (result.aggregate && result.passing.kind == Passing::Kind::Result)
        result_object = b.result_pointer();
    if (member)
        this_value = b.parameter(0, Scalar::Ptr);
    if (passed_parameters)
        parameter_slots(f, passed, b);
    /* [class.base.init]/13: a constructor initializes the bases, then the
       members, before its compound-statement */
    if (f.is_constructor())
        initialize_subobjects(*f.object_class(), *this_value, f, b);
    /* [class.cdtor]/4: "When a virtual function is called directly or
       indirectly from a constructor or from a destructor ... the function
       called is the final overrider in the constructor’s or destructor’s
       class" */
    Optional<Class> of = f.object_class();
    if (f.name().is_destructor() && of->is_polymorphic())
        store_vtable_pointer(*of, *this_value, b);
    /* [abi:vague-vtable]: the virtual table with its key function */
    if (of && !as) {
        auto key = key_function(*of);
        if (key && *key == f)
            (void)vtable_symbol(*of);
    }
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
        if (returns.is_void()) {
            leave(b);
            b.return_void();
        } else if (f.is_main()) {
            leave(b);
            b.return_value(
                b.to_piece(b.integer(vir::Type::I32, 0), Scalar::I32));
        } else
            b.trap();
    }
    if (!b.finish()) {
        context.not_yet(f.where(), "implimits", "a function past a VIR limit");
        return;
    }
    codegen::gen::NamedBlocks named;
    b.take_named_blocks(named);
    back_end.function_body(symbol, built, named);
    /* [abi:mangling-special-ctor-dtor]: of a class without virtual bases
       the complete object constructor (C1) is the base object
       constructor's (C2) body ([impl.clang]: an alias of it; another copy
       here, the back end making no alias); an inline one's C1 is made
       where it is used, which calls only C2 */
    if ((f.is_constructor() || f.name().is_destructor()) && !as &&
        !defined_where_used(f) && !implicitly_instantiated(f)) {
        OwnedBuffer name;
        Mangler(context, name.get()).complete_constructor_symbol(f);
        Symbol complete;
        if (f.explicitly() == Explicitly::Instantiated)
            complete = back_end.explicitly_instantiated_function(name.data(),
                                                                 name.size());
        else
            complete = back_end.defined_function(name.data(), name.size(),
                                                 f.has_internal_linkage());
        function(f, complete);
    }
}

/* [basic.scope.param]/1: each named parameter is a variable of the
   function parameter scope, in order: its incoming value stored in its
   own slot (every parameter is read before any other instruction) */
void Lowering::parameter_slots(Function f, const OwnedArray<Passed> &passed,
                               FunctionBuilder &b)
{
    /* each group's pieces: a scalar's, an object's in registers, or the
       address of one passed in memory (SPEC-vir.md 9.3) */
    OwnedArray<Value> incoming;
    OwnedArray<uint32_t> first;
    for (uint32_t group = 0; group < passed.size(); group++) {
        const Passed &p = passed[group];
        first.append(incoming.size());
        /* (a member function's object pointer is group 0) */
        uint32_t slot = group;
        if (f.object_class())
            slot++;
        if (!p.aggregate) {
            incoming.append(b.parameter(slot, p.scalar));
        } else if (p.passing.kind == Passing::Kind::Registers) {
            for (uint32_t k = 0; k < p.passing.pieces; k++)
                incoming.append(
                    b.parameter_piece(slot, k, p.passing.classes[k]));
        } else {
            incoming.append(b.parameter(slot, Scalar::Ptr));
        }
    }
    /* (the named parameters' variables, in the order of the list) */
    Scope::Members variable = f.parameter_scope()->begin();
    for (auto [parameter, p, pieces] :
         std::views::zip(f.definition_parameters(), passed, first)) {
        if (!parameter.name)
            continue;
        /* an object of class type: the caller's copy in memory, or a
           frame object the pieces (none of an empty class's) are stored
           to */
        if (p.aggregate) {
            Value object;
            if (p.passing.kind == Passing::Kind::Registers) {
                object = temporary(parameter.type, b);
                if (p.passing.pieces)
                    b.store_pieces(p.passing, object,
                                   context.layout(parameter.type)->alignment,
                                   &incoming[pieces]);
            } else {
                object = incoming[pieces];
            }
            locals[(*variable).index()] = object;
            ++variable;
            continue;
        }
        Value piece = incoming[pieces];
        Scalar scalar = p.scalar;
        Value slot = local_slot(*(*variable).as_variable(), scalar, b);
        b.store({.address = slot,
                 .scalar = scalar,
                 .align = scalar_bytes(scalar),
                 .is_volatile = parameter.type.is_volatile()},
                b.from_piece(piece, scalar));
        ++variable;
    }
}

/* a slot of the frame for a local variable held in `scalar` */
Value Lowering::local_slot(Variable v, Scalar scalar, FunctionBuilder &b)
{
    uint32_t alignment =
        std::max(scalar_bytes(scalar), v.symbol_attributes().alignment);
    Value slot = b.slot(scalar_bytes(scalar), alignment);
    locals[v.index()] = slot;
    return slot;
}

/* [class.dtor]/8: an object of `type` is destroyed by nothing: a scalar,
   or (an array of) a class whose destructor is trivial */
static bool trivially_destructible(Type type)
{
    while (auto array = type.as_array())
        type = array->element();
    auto c = type.as_class();
    return !c || !c->has_nontrivial_destructor();
}

static ObjectLinkage object_linkage(Variable v)
{
    if (v.is_thread_local())
        return ObjectLinkage::InternalThread;
    if (v.has_internal_linkage())
        return ObjectLinkage::Internal;
    if (v.explicitly() == Explicitly::Instantiated)
        return ObjectLinkage::Instantiated;
    /* ([abi:vague]: a variable template's implicit specialization, in
       each unit that uses it) */
    if (is_inline_variable(v) || v.specialization())
        return ObjectLinkage::Vague;
    /* (and a static data member of a class template specialization, but one
       explicitly specialized: [temp.expl.spec]) */
    if (v.instantiated_from() && v.explicitly() != Explicitly::Specialized)
        return ObjectLinkage::Vague;
    return ObjectLinkage::External;
}

/* [basic.start.static]/2: the object of a variable of a namespace or
   class, with its initial value */
void Lowering::variable(Variable v)
{
    /* [dcl.pre]/11: an extern declaration defines nothing (its symbol is
       made when it is read) */
    if (!v.is_defined() || symbols[v.index()])
        return;
    /* [basic.start.term]/1: a destructor registered to run at exit, not
       lowered yet ([dcl.constexpr]/10: a constexpr variable's does
       nothing) */
    if (!trivially_destructible(v.type()) && !v.is_constexpr()) {
        context.not_yet(v.where(), "basic.start.term",
                        "lowering a variable with a non-trivial destructor");
        return;
    }
    /* (its wrapper function is exported, too: not made yet) */
    if (v.is_thread_local() && !v.has_internal_linkage()) {
        context.not_yet(v.where(), "basic.stc.thread",
                        "lowering a thread_local variable with external "
                        "linkage");
        return;
    }
    OwnedBuffer name;
    Mangler(context, name.get()).symbol(v);
    if (static_object(v, name, object_linkage(v)))
        symbol_attributes(v, *symbols[v.index()]);
}

/* the fold of `e`, the value its code would compute (no diagnostics; a
   node with none is not walked again) */
/* the value the evaluation of `e` made, as it is held at run time */
Optional<int64_t> Lowering::modelled_value(Expression e,
                                           const EvaluationResult &result)
{
    if (result.status != EvaluationStatus::Value ||
        points_to_member_function(e.type()))
        return none_value;
    return held_value(e.type(), result.value);
}

/* the constant `value` of scalar type `type` as it is held at run time */
int64_t Lowering::held_value(Type type, uint64_t value)
{
    if (type.as_member_pointer())
        return data_member_offset(type, value);
    return static_cast<int64_t>(value);
}

Optional<int64_t> Lowering::constant(Expression e)
{
    return modelled_value(e, folding.evaluate(e));
}

void Lowering::statement(Statement s, FunctionBuilder &b)
{
    /* (what follows a jump is not reached: not built, but for a case label
       a switch jumps to, in it or in a block of it) */
    if (failed)
        return;
    if (b.is_terminated() && s.kind() != StatementKind::Case &&
        s.kind() != StatementKind::Compound)
        return;
    switch (s.kind()) {
    case StatementKind::Compound: {
        Optional<Value> outer = block_stack;
        Restore<bool> enclosing(enclosing_block_stack);
        enclosing_block_stack = enclosing_block_stack || outer;
        block_stack = none_value;
        uint32_t mark = live.size();
        for (Statement inner : s.statements())
            statement(inner, b);
        /* [stmt.dcl]/2: "Variables with automatic storage duration
           declared in the block are destroyed on exit from the block", in
           the reverse order of their construction ([stmt.jump]/2) */
        if (!b.is_terminated())
            destroy_live(mark, b);
        live.resize(mark);
        /* [ext:clang_vla] the block's arrays end with it (a return gives
           the stack back too) */
        if (block_stack && !b.is_terminated())
            b.stack_restore(*block_stack);
        block_stack = outer;
        return;
    }
    /* [stmt.if]/1: "If the condition yields true the first substatement
       is executed.  If the else part of the selection statement is present
       and the condition yields false, the second substatement is
       executed."  /3: the init-statement's objects are the statement's,
       destroyed after it; the condition is a full-expression
       ([intro.execution]/5) */
    case StatementKind::If: {
        using codegen::gen::Label;
        uint32_t mark = live.size();
        if (auto init = s.init_statement())
            statement(*init, b);
        uint32_t condition_mark = live.size();
        Value condition = expression(s.condition(), b);
        end_full_expression(condition_mark, b);
        if (b.is_terminated() || failed)
            return;
        Label then = b.label();
        Label otherwise = b.label();
        Label joined = b.label();
        b.branch_if(condition, then, otherwise);
        b.place(then);
        substatement(s.then_statement(), b);
        if (!b.is_terminated())
            b.branch(joined);
        b.place(otherwise);
        if (auto second = s.else_statement())
            substatement(*second, b);
        b.place(joined);
        destroy_live(mark, b);
        live.resize(mark);
        return;
    }
    case StatementKind::While:
    case StatementKind::Do:
    case StatementKind::For:
        loop(s, b);
        return;
    case StatementKind::Switch:
        switch_statement(s, b);
        return;
    /* [stmt.switch]/5: "control is passed to the statement following the
       matched case label" */
    case StatementKind::Case: {
        /* (a jump past the declaration of an object with a destructor
           would destroy one never made: [stmt.dcl]/3 allows it of none) */
        if (live.size() != jump_targets[jump_targets.size() - 1].mark)
            refuse(s.where(), "stmt.dcl",
                   "a case label past an object with a destructor");
        /* (each_case collected the labels in the order they are lowered
           in) */
        if (case_next >= case_labels.size() ||
            !(case_labels[case_next].label == s))
            VBUG("a case label out of its switch's order");
        b.place(case_labels[case_next].at);
        case_next++;
        statement(s.labeled(), b);
        return;
    }
    /* [dcl.attr.fallthrough]: a null statement */
    case StatementKind::Fallthrough:
        return;
    case StatementKind::Break:
        jump_out(true, b);
        return;
    case StatementKind::Continue:
        jump_out(false, b);
        return;
    /* [dcl.pre]/6: it declares nothing (a pattern's alone is kept) */
    case StatementKind::StaticAssert:
        return;
    /* [stmt.dcl]/2: "Variables with automatic storage duration are
       initialized each time their declaration-statement is executed" */
    case StatementKind::Declaration:
        for (Variable v : s.variables())
            local_variable(v, b);
        return;
    /* [stmt.expr]/1: the expression is evaluated for its effects */
    case StatementKind::Expression:
        if (auto operand = s.operand()) {
            uint32_t mark = live.size();
            discarded(*operand, b);
            end_full_expression(mark, b);
        }
        return;
    case StatementKind::Return: {
        /* [stmt.return]/2: the operand copy-initializes the result; one of
           type void is evaluated, then the function returns */
        /* [stmt.jump]/2: "On exit from a scope (however accomplished),
           objects with automatic storage duration ... that have been
           constructed in that scope are destroyed in the reverse order of
           their construction", after the result is initialized
           ([stmt.return]/3) */
        auto operand = s.operand();
        if (!operand) {
            leave(b);
            b.return_void();
            return;
        }
        if (operand->type().is_void()) {
            discarded(*operand, b);
            leave(b);
            if (!failed)
                b.return_void();
            return;
        }
        /* [dcl.init]/17.6.1: an object of class type is made in the
           caller's object, or in a frame object whose pieces are returned */
        if (returned.aggregate) {
            const Passing &p = returned.passing;
            Value at = result_object.value_or(Value{});
            if (!result_object)
                at = temporary(lowered->return_type(), b);
            initialize_object(*operand, at, b);
            std::array<Value, 4> pieces{};
            if (p.kind == Passing::Kind::Registers)
                b.load_pieces(p, at, p.align, pieces.data());
            leave(b);
            if (!failed)
                b.return_pieces(p, pieces.data());
            return;
        }
        /* [dcl.init.ref]: a reference result is bound to the operand's
           glvalue: its address is returned */
        Scalar scalar = *scalar_of(lowered->return_type());
        Value value = initial_value(lowered->return_type(), *operand, b);
        leave(b);
        if (!failed)
            b.return_value(b.to_piece(value, scalar));
        return;
    }
    }
}

/* [stmt.while]/1, [stmt.do]/2, [stmt.for]/1: the condition tested before
   each execution of the body (after it, of a do), a for's expression
   evaluated after the body and before the next test; continue jumps to
   that test or expression, break past the loop ([stmt.cont]/1,
   [stmt.break]/1) */
void Lowering::loop(Statement s, FunctionBuilder &b)
{
    using codegen::gen::Label;
    uint32_t mark = live.size();
    if (auto init = s.init_statement())
        statement(*init, b);
    if (b.is_terminated() || failed)
        return;
    Label test = b.label();
    Label body = b.label();
    Label next = b.label();
    Label exit = b.label();
    bool is_do = s.kind() == StatementKind::Do;
    if (is_do)
        b.branch(body);
    b.place(test);
    if (auto condition = s.loop_condition()) {
        uint32_t condition_mark = live.size();
        Value value = expression(*condition, b);
        end_full_expression(condition_mark, b);
        if (b.is_terminated() || failed)
            return;
        b.branch_if(value, body, exit);
    }
    b.place(body);
    jump_targets.append({.break_to = exit,
                         .continue_to = next,
                         .continues = true,
                         .mark = live.size()});
    substatement(s.body(), b);
    jump_targets.resize(jump_targets.size() - 1);
    b.place(next);
    if (auto increment = s.increment()) {
        uint32_t increment_mark = live.size();
        discarded(*increment, b);
        end_full_expression(increment_mark, b);
    }
    if (!b.is_terminated())
        b.branch(test);
    b.place(exit);
    destroy_live(mark, b);
    live.resize(mark);
}

/* [stmt.switch]/5: the condition evaluated, then a jump to the matching
   case label, else to the default label, else past the statement */
void Lowering::switch_statement(Statement s, FunctionBuilder &b)
{
    using codegen::gen::Label;
    using codegen::gen::SwitchArm;
    uint32_t mark = live.size();
    if (auto init = s.init_statement())
        statement(*init, b);
    if (b.is_terminated() || failed)
        return;
    Expression condition = *s.loop_condition();
    Optional<Scalar> scalar = scalar_of(condition.type());
    if (!scalar) {
        refuse(condition.where(), "stmt.switch", "a condition of this type");
        return;
    }
    uint32_t condition_mark = live.size();
    Value value = expression(condition, b);
    end_full_expression(condition_mark, b);
    if (b.is_terminated() || failed)
        return;
    uint32_t bytes = scalar_bytes(*scalar);
    Scalar selector_scalar = Scalar::I32;
    if (bytes == 8)
        selector_scalar = Scalar::I64;
    Value selector = value;
    if (*scalar != selector_scalar)
        selector = b.convert(value, *scalar, selector_scalar);
    uint64_t mask = ~uint64_t{0};
    if (bytes < 8)
        mask = (uint64_t{1} << 32) - 1;
    uint32_t outer_base = case_base;
    uint32_t outer_next = case_next;
    case_base = case_labels.size();
    case_next = case_base;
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
            if (!label.case_value())
                *fallback = at;
        }
    };
    Collect collect{.labels = case_labels, .b = b, .fallback = &fallback};
    each_case(s.body(), collect);
    OwnedArray<SwitchArm> arms;
    for (uint32_t i = case_base; i < case_labels.size(); i++)
        if (auto v = case_labels[i].label.case_value())
            arms.append({.lo = *v & mask,
                         .hi = *v & mask,
                         .target = case_labels[i].at});
    std::sort(
        arms.begin(), arms.end(),
        [](const SwitchArm &x, const SwitchArm &y) { return x.lo < y.lo; });
    b.switch_on(selector, fallback, arms.begin(), arms.size());
    jump_targets.append({.break_to = exit,
                         .continue_to = exit,
                         .continues = false,
                         .mark = live.size()});
    substatement(s.body(), b);
    jump_targets.resize(jump_targets.size() - 1);
    case_labels.resize(case_base);
    case_base = outer_base;
    case_next = outer_next;
    b.place(exit);
    destroy_live(mark, b);
    live.resize(mark);
}

/* [stmt.jump]/2: on exit from the loop's or switch's scopes, their live
   objects are destroyed; then the jump */
void Lowering::jump_out(bool is_break, FunctionBuilder &b)
{
    for (uint32_t i = jump_targets.size(); i > 0; i--) {
        const JumpTarget &target = jump_targets[i - 1];
        if (!is_break && !target.continues)
            continue;
        destroy_live(target.mark, b);
        if (is_break)
            b.branch(target.break_to);
        else
            b.branch(target.continue_to);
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
    if (!b.is_terminated())
        destroy_live(mark, b);
    live.resize(mark);
}

/* [basic.stc.auto]: a local variable's object, a slot of its scalar (an
   object of class type is not read: no copy yet) */
void Lowering::local_variable(Variable v, FunctionBuilder &b)
{
    /* an object of class type: a frame object, initialized by a copy or
       a call's result (none: [dcl.init]/7.1, a trivial default
       constructor, an indeterminate value) */
    if (v.storage_duration() == StorageDuration::Static) {
        static_local(v);
        return;
    }
    /* [dcl.constexpr]/10: the value its constant evaluation found */
    if (v.is_constexpr() && v.constant_state() == ConstantState::Constant) {
        constant_local(v, b);
        return;
    }
    if (v.type().as_class()) {
        Value object = object_slot(v, b);
        locals[v.index()] = object;
        uint32_t mark = live.size();
        if (auto initializer = v.initializer())
            initialize_object(*initializer, object, b);
        /* [dcl.init]/7.1: default-initialization calls the default
           constructor */
        else
            default_initialize(*v.type().as_class(), object, b);
        end_full_expression(mark, b);
        if (v.type().as_class()->has_nontrivial_destructor())
            live.append({.of = *v.type().as_class(), .at = object});
        return;
    }
    if (points_to_member_function(v.type()) && held_in_memory(v.type())) {
        Value object = object_slot(v, b);
        locals[v.index()] = object;
        uint32_t mark = live.size();
        if (auto initializer = v.initializer())
            initialize_object(*initializer, object, b);
        end_full_expression(mark, b);
        return;
    }
    if (auto array = v.type().as_array(); array) {
        local_array(v, *array, b);
        return;
    }
    Optional<Scalar> scalar = scalar_of(v.type());
    if (!scalar) {
        refuse(v.where(), "basic.stc.auto", "lowering a local of this type");
        return;
    }
    Value slot = local_slot(v, *scalar, b);
    /* [dcl.init]/12: no initializer, an indeterminate value */
    uint32_t mark = live.size();
    if (auto initializer = v.initializer())
        b.store({.address = slot,
                 .scalar = *scalar,
                 .align = scalar_bytes(*scalar),
                 .is_volatile = v.type().is_volatile()},
                initial_value(v.type(), *initializer, b));
    /* [class.temporary]/6: a temporary a reference is bound to lives as
       long as the reference, not lowered yet */
    if (v.type().as_reference() && live.size() > mark) {
        refuse(v.where(), "class.temporary",
               "lowering the lifetime extension of a temporary with a "
               "non-trivial destructor");
        return;
    }
    end_full_expression(mark, b);
}

/* a constexpr variable of a block, whose value is found */
void Lowering::constant_local(Variable v, FunctionBuilder &b)
{
    Type type = v.type();
    auto scalar = scalar_of(type);
    if (!scalar) {
        Value object = object_slot(v, b);
        locals[v.index()] = object;
        if (points_to_member_function(type)) {
            store_member_function(
                member_function_words(type, v.constant_value()), object, b);
            return;
        }
        copy_constant(static_cast<uint32_t>(v.constant_value()), object,
                      v.where(), b);
        if (auto c = type.as_class(); c && c->has_nontrivial_destructor())
            live.append({.of = *c, .at = object});
        return;
    }
    Value slot = local_slot(v, *scalar, b);
    Value stored;
    if (*scalar == Scalar::Ptr)
        stored = address_value(v.constant_value(), v.where(), b);
    else
        stored =
            constant_value(*scalar, held_value(type, v.constant_value()), b);
    b.store({.address = slot,
             .scalar = *scalar,
             .align = scalar_bytes(*scalar),
             .is_volatile = type.is_volatile()},
            stored);
}

/* [class.default.ctor]/4: "the implicitly-defined default constructor
   performs the set of initializations of the class that would be performed
   by a user-written default constructor for that class with no
   ctor-initializer and an empty compound-statement"; a declared one is
   called */
void Lowering::default_initialize(Class c, Value at, FunctionBuilder &b)
{
    if (!c.default_constructor_is_implicit()) {
        call_default_constructor(c, at, b);
        return;
    }
    if (c.has_trivial_default_constructor())
        return;
    call_constructor(implicit_member(c, false), at, b);
}

/* [class.default.ctor]/1: the class's default constructor, called for the
   object at `at` (the analysis found it exists, [class.default.ctor]/2) */
void Lowering::call_default_constructor(Class c, Value at, FunctionBuilder &b)
{
    auto constructor = c.default_constructor();
    if (!constructor) {
        refuse(c.where(), "class.default.ctor",
               "lowering a class without a default constructor");
        return;
    }
    call_constructor(function_symbol(*constructor), at, b);
}

/* [class.dtor]/15: "A destructor is invoked implicitly ... for a
   constructed object with automatic storage duration ... when the block
   in which an object is created exits"; a trivial one, never */
void Lowering::destroy(Class c, Value at, FunctionBuilder &b)
{
    if (!c.has_nontrivial_destructor())
        return;
    if (auto declared = c.provided_destructor())
        call_constructor(function_symbol(*declared), at, b);
    else
        call_constructor(implicit_member(c, true), at, b);
}

void Lowering::destroy_live(uint32_t mark, FunctionBuilder &b)
{
    for (const LiveObject &l :
         std::views::reverse(std::views::drop(live, mark)))
        destroy(l.of, l.at, b);
}

/* [class.temporary]/4: the temporaries made since `mark` destroyed, in
   the reverse order of their construction ([class.temporary]/5) */
void Lowering::end_full_expression(uint32_t mark, FunctionBuilder &b)
{
    if (!b.is_terminated())
        destroy_live(mark, b);
    live.resize(mark);
}

void Lowering::leave(FunctionBuilder &b)
{
    destroy_live(0, b);
    if (lowered && lowered->name().is_destructor())
        destroy_subobjects(*lowered->object_class(), *this_value, b);
}

/* [class.dtor]/14: "After executing the body of the destructor and
   destroying any objects with automatic storage duration allocated within
   the body, a destructor for class X calls the destructors for X’s direct
   non-variant non-static data members, the destructors for X’s
   non-virtual direct base classes", "in the reverse order of the
   completion of their constructor" */
void Lowering::destroy_subobjects(Class c, Value at, FunctionBuilder &b)
{
    OwnedArray<DataMember> members;
    for (Declaration d : c.members())
        if (auto member = d.as_data_member())
            members.append(*member);
    for (DataMember member : std::views::reverse(members)) {
        Type type = member.type();
        if (auto array = type.as_array()) {
            Type element = array->element();
            while (auto inner = element.as_array())
                element = inner->element();
            auto inner = element.as_class();
            if (inner && inner->has_nontrivial_destructor())
                refuse(member.where(), "class.dtor",
                       "lowering the destruction of an array member");
            continue;
        }
        auto inner = type.as_class();
        if (!inner || !inner->has_nontrivial_destructor())
            continue;
        Value place = at;
        if (member.offset())
            place = b.offset(at, static_cast<int64_t>(member.offset()));
        destroy(*inner, place, b);
    }
    for (BaseClass base : std::views::reverse(c.bases())) {
        Value place = at;
        if (base.offset)
            place = b.offset(at, static_cast<int64_t>(base.offset));
        destroy(base.base, place, b);
    }
}

/* a call of a constructor without parameters for the object at `at` */
void Lowering::call_constructor(Symbol constructor, Value at,
                                FunctionBuilder &b)
{
    AbiSignature abi;
    abi_signature(Type::fundamental(FundamentalType::Void), {}, false, true,
                  abi);
    Value callee = b.symbol_address(constructor.reference());
    Value object = b.to_piece(at, Scalar::Ptr);
    (void)b.call(callee, abi.signature, &object, 1, Scalar::I32, false);
}

/* [class.base.init]/9: "In a non-delegating constructor, if a given
   potentially constructed subobject is not designated by a
   mem-initializer-id ... then if the entity is a non-static data member
   that has a default member initializer, the entity is initialized from
   its default member initializer; otherwise ... the entity is
   default-initialized"; /13: "direct base classes are initialized in
   declaration order as they appear in the base-specifier-list ... Then,
   non-static data members are initialized in the order they were declared
   in the class definition".  `this` is the object's address while the
   initializers are evaluated */
void Lowering::initialize_subobjects(Class c, Value at,
                                     Optional<Function> constructor,
                                     FunctionBuilder &b)
{
    Optional<Value> outer = this_value;
    this_value = at;
    for (BaseClass base : c.bases()) {
        Value place = at;
        if (base.offset)
            place = b.offset(at, static_cast<int64_t>(base.offset));
        Optional<Expression> initializer;
        if (constructor)
            initializer = constructor->member_initializer(base.base);
        uint32_t mark = live.size();
        if (initializer)
            initialize_object(*initializer, place, b);
        else
            default_initialize(base.base, place, b);
        end_full_expression(mark, b);
    }
    /* [class.cdtor]/4: after the bases, before the members */
    if (c.is_polymorphic())
        store_vtable_pointer(c, at, b);
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        Value place = at;
        if (member->offset())
            place = b.offset(at, static_cast<int64_t>(member->offset()));
        Type type = member->type();
        Optional<Expression> initializer;
        if (constructor)
            initializer = constructor->member_initializer(*member);
        if (!initializer)
            initializer = member->default_initializer();
        /* [intro.execution]/5: each initializer a full-expression */
        uint32_t mark = live.size();
        if (initializer && member->bit_width()) {
            store_bit_field(*member, place,
                            initial_value(type, *initializer, b),
                            type.is_volatile(), b);
        } else if (initializer) {
            if (held_in_memory(type)) {
                aligned_object(*member);
                initialize_object(*initializer, place, b);
            } else if (auto scalar = scalar_of(type)) {
                b.store({.address = place,
                         .scalar = *scalar,
                         .align = alignment_in(*member, scalar_bytes(*scalar)),
                         .is_volatile = type.is_volatile()},
                        initial_value(type, *initializer, b));
            } else {
                refuse(member->where(), "class.base.init",
                       "lowering a member initializer of this type");
            }
        } else if (auto inner = type.as_class()) {
            default_initialize(*inner, place, b);
        } else if (!trivially_default_constructible(type)) {
            refuse(member->where(), "class.base.init",
                   "lowering the default initialization of an array of "
                   "classes");
        }
        end_full_expression(mark, b);
    }
    this_value = outer;
}

/* [dcl.init.aggr]/4.2: "the element is copy-initialized from the
   corresponding initializer-clause", in order, each a full-expression
   ([intro.execution]/5) */
void Lowering::initialize_aggregate(Expression aggregate, Value at,
                                    FunctionBuilder &b)
{
    Class c = *aggregate.type().as_class();
    OwnedArray<Expression> elements;
    for (Expression element : aggregate.arguments())
        elements.append(element);
    Optional<Value> outer = this_value;
    /* [dcl.init.aggr]/5: a union's one element initializes its first
       member, or the one whose default member initializer it is */
    bool union_ = c.key() == ClassKey::Union;
    Optional<DataMember> chosen;
    if (union_ && !elements.empty())
        chosen = aggregate.declaration()->as_data_member();
    uint32_t i = 0;
    for (Declaration d : c.members()) {
        auto member = d.as_data_member();
        if (!member)
            continue;
        if (i == elements.size())
            break;
        if (union_ && !(Declaration(*member) == Declaration(*chosen)))
            continue;
        Expression element = elements[i++];
        /* a default member initializer's `this` is the aggregate's
           ([class.mem]/9); an element's is the enclosing function's */
        this_value = outer;
        if (Optional<Expression> initializer = member->default_initializer();
            initializer && *initializer == element)
            this_value = at;
        Value place = at;
        if (member->offset())
            place = b.offset(at, static_cast<int64_t>(member->offset()));
        Type type = member->type();
        if (member->bit_width()) {
            store_bit_field(*member, place, initial_value(type, element, b),
                            type.is_volatile(), b);
        } else if (held_in_memory(type)) {
            aligned_object(*member);
            initialize_object(element, place, b);
        } else if (auto scalar = scalar_of(type)) {
            b.store({.address = place,
                     .scalar = *scalar,
                     .align = alignment_in(*member, scalar_bytes(*scalar)),
                     .is_volatile = type.is_volatile()},
                    initial_value(type, element, b));
        } else {
            refuse(member->where(), "dcl.init.aggr",
                   "lowering the initialization of a member of this type");
        }
    }
    this_value = outer;
}

/* the bytes of an object of `type` and the alignment of its scalars: of
   a scalar, or an array of them of constant bounds; none for another */
static bool constant_layout(const Lowering &lowering, Type type,
                            uint64_t &bytes, uint32_t &align)
{
    if (auto array = type.as_array()) {
        if (!array->has_bound() ||
            !constant_layout(lowering, array->element(), bytes, align))
            return false;
        bytes *= array->bound();
        return true;
    }
    if (points_to_member_function(type) && lowering.held_in_memory(type)) {
        bytes = 16;
        align = 8;
        return true;
    }
    auto scalar = lowering.scalar_of(type);
    if (!scalar)
        return false;
    bytes = scalar_bytes(*scalar);
    align = static_cast<uint32_t>(bytes);
    return true;
}

/* [dcl.array]: a local array's object, uninitialized: of constant bound
   a slot of the frame; [ext:clang_vla] of a run-time bound, its bound
   evaluated here and the bytes taken from the stack (as the old
   vir-build's variable_array: a stack_save before the block's first) */
void Lowering::local_array(Variable v, ArrayType array, FunctionBuilder &b)
{
    if (!trivially_destructible(v.type())) {
        refuse(v.where(), "class.dtor",
               "lowering an array of a class with a non-trivial destructor");
        return;
    }
    if (!trivially_default_constructible(v.type())) {
        refuse(v.where(), "class.default.ctor",
               "lowering an array of a class with default member "
               "initializers");
        return;
    }
    if (v.initializer()) {
        refuse(v.where(), "dcl.init.aggr", "lowering an initialized array");
        return;
    }
    uint64_t element = 0;
    uint32_t align = 0;
    if (!array.is_variable()) {
        if (!constant_layout(*this, v.type(), element, align)) {
            refuse(v.where(), "dcl.array", "lowering an array of this type");
            return;
        }
        align = std::max(align, v.symbol_attributes().alignment);
        locals[v.index()] = b.slot(element, align);
        return;
    }
    if (!constant_layout(*this, array.element(), element, align)) {
        refuse(v.where(), "ext:clang_vla",
               "lowering a variable length array of this element type");
        return;
    }
    Value count = expression(context.expression(array.variable_bound()), b);
    Value bytes = b.binary(
        codegen::gen::Binary::Mul, count,
        b.integer(vir::Type::I64, static_cast<int64_t>(element)), false, false);
    if (!block_stack)
        block_stack = b.stack_save();
    locals[v.index()] = b.stack_allocate(bytes);
}

/* the value an object of `type` is initialized with: a reference's is
   the address of the glvalue it is bound to ([dcl.init.ref]/5), another's
   the prvalue */
Value Lowering::initial_value(Type type, Expression initializer,
                              FunctionBuilder &b)
{
    if (type.as_reference())
        return address(initializer, b);
    return expression(initializer, b);
}

/* [expr.context]/2: a discarded-value expression: its effects, the calls
   in it wherever they are (`*g();` calls g; a non-volatile glvalue is not
   read) */
void Lowering::discarded(Expression e, FunctionBuilder &b)
{
    switch (e.kind()) {
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::IndirectCall:
        call(e, b);
        return;
    /* (a volatile object is read: the analysis converted it for that,
       [expr.context]/2) */
    case ExpressionKind::LvalueToRvalue:
        if (e.operand().type().is_volatile()) {
            (void)expression(e, b);
            return;
        }
        discarded(e.operand(), b);
        return;
    case ExpressionKind::Conversion:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
    case ExpressionKind::Unary:
    case ExpressionKind::Materialize:
    case ExpressionKind::BitCast:
        discarded(e.operand(), b);
        return;
    /* [class.temporary]/2: a temporary the constructor or the elements
       initialize */
    case ExpressionKind::Construct:
    case ExpressionKind::ValueInitialize:
    case ExpressionKind::Aggregate: {
        Value object = temporary(e.type(), b);
        initialize_object(e, object, b);
        /* [class.temporary]/4: destroyed as the last step of the
           full-expression (after a comma's right operand,
           [expr.comma]/1): the statement's end_full_expression */
        Class c = *e.type().as_class();
        if (c.has_nontrivial_destructor())
            live.append({.of = c, .at = object});
        return;
    }
    /* (and [expr.comma]/1: the left operand, then the right) */
    case ExpressionKind::Binary:
    case ExpressionKind::Comma:
    case ExpressionKind::MemberPointerAccess:
        discarded(e.left(), b);
        discarded(e.right(), b);
        return;
    case ExpressionKind::Logical:
        (void)logical(e, b);
        return;
    case ExpressionKind::Conditional:
        discarded_conditional(e, b);
        return;
    /* [expr.ref]/1: "The postfix expression before the dot or arrow is
       evaluated" */
    case ExpressionKind::Member:
        discarded(e.object(), b);
        return;
    case ExpressionKind::Assignment:
        (void)assign(e, b);
        return;
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::Dependent:
    case ExpressionKind::UnresolvedName:
    case ExpressionKind::DependentMember:
    case ExpressionKind::DependentScopeName:
    case ExpressionKind::VariableTemplateId:
    case ExpressionKind::Requires:
    case ExpressionKind::Requirement:
        VBUG("a template's dependent expression lowered");
    case ExpressionKind::PostIncrement:
        (void)assign(e.operand(), b);
        return;
    case ExpressionKind::Literal:
    case ExpressionKind::StringLiteral:
    case ExpressionKind::Name:
    case ExpressionKind::MemberAddress:
    case ExpressionKind::This:
    case ExpressionKind::Assigned:
    case ExpressionKind::TypeTrait:
    case ExpressionKind::Noexcept:
    case ExpressionKind::ConstantProbe:
    case ExpressionKind::Constant:
    case ExpressionKind::Enumerator:
    case ExpressionKind::SizeOf:
    case ExpressionKind::OffsetOf:
        return;
    }
}

/* [expr.call]: a call of a function, named or through a pointer, whose
   parameters and result are scalars: the result's value, if it has one */
/* [impl.clang]: the operation of a builtin function's call */
Value Lowering::builtin_call(Expression e, FunctionBuilder &b)
{
    if (e.called().builtin() == BuiltinId::Fabsl) {
        refuse(e.where(), "basic.fundamental", "lowering a long double");
        return b.integer(vir::Type::I32, 0);
    }
    ScratchFrame<Value> arguments(context.scratch);
    for (Expression argument : e.arguments())
        arguments.append(expression(argument, b));
    switch (e.called().builtin()) {
    case BuiltinId::Expect:
        return arguments[0];
    case BuiltinId::Popcountg: {
        Scalar from = *scalar_of((*e.arguments().begin()).type());
        Scalar word = Scalar::U32;
        if (codegen::gen::scalar_size(from) == 8)
            word = Scalar::U64;
        Value x = b.convert(arguments[0], from, word);
        return b.convert(b.population(x, popcount_instruction), word,
                         Scalar::I32);
    }
    case BuiltinId::MulOverflow: {
        auto next = e.arguments().begin();
        std::array<codegen::gen::Signed, 2> operands;
        for (uint32_t i = 0; i < 2; i++, ++next) {
            Scalar from = *scalar_of((*next).type());
            operands[i] = {.value = b.convert(arguments[i], from, Scalar::I64),
                           .is_signed = codegen::gen::scalar_is_signed(from)};
        }
        Scalar to = *scalar_of((*next).type().as_pointer()->pointee());
        Value stored{};
        Value over = b.mixed_overflow(codegen::gen::Binary::Mul, operands[0],
                                      operands[1], to, stored);
        b.store(
            {.address = arguments[2], .scalar = to, .align = scalar_bytes(to)},
            b.convert(stored, Scalar::I64, to));
        return b.convert(over, Scalar::U32, Scalar::Bool);
    }
    case BuiltinId::Fabs:
    case BuiltinId::Fabsf:
        return b.absolute(arguments[0]);
    case BuiltinId::Alloca:
        /* [ext:clang_vla]: a variable length array's end gives the stack
           back, a later alloca's block with it */
        if (block_stack || enclosing_block_stack)
            refuse(e.where(), "expr",
                   "lowering __builtin_alloca where a variable length array "
                   "is in scope");
        return b.stack_allocate(arguments[0]);
    case BuiltinId::MemCmp:
    case BuiltinId::MemChr:
    case BuiltinId::MemCpy:
    case BuiltinId::MemMove:
    case BuiltinId::MemSet:
    case BuiltinId::StrCmp:
    case BuiltinId::StrLen:
    case BuiltinId::LAbs:
    case BuiltinId::LLAbs:
    case BuiltinId::None:
    case BuiltinId::AddressOf:
    case BuiltinId::ConstantP:
    case BuiltinId::IsConstantEvaluated:
        break;
    case BuiltinId::Fabsl:
        refuse(e.where(), "basic.fundamental", "lowering a long double");
        return b.integer(vir::Type::I32, 0);
    }
    VBUG("a call of no builtin function lowered as one");
}

/* the argument `argument` of a parameter of `type`, as it is passed: a
   scalar, or an object's pieces or its address */
void Lowering::argument_pieces(Expression argument, Type type, const Passed &p,
                               OwnedArray<Value> &out, FunctionBuilder &b)
{
    if (!p.aggregate) {
        out.append(b.to_piece(initial_value(type, argument, b), p.scalar));
        return;
    }
    Value object = temporary(type, b);
    initialize_object(argument, object, b);
    if (p.passing.kind != Passing::Kind::Registers) {
        out.append(object);
        return;
    }
    std::array<Value, 4> pieces{};
    b.load_pieces(p.passing, object, context.layout(type)->alignment,
                  pieces.data());
    for (uint32_t k = 0; k < p.passing.pieces; k++)
        out.append(pieces[k]);
}

Value Lowering::call(Expression e, FunctionBuilder &b, Optional<Value> into)
{
    Optional<Function> named;
    Type returns = Type::fundamental(FundamentalType::Void);
    bool variadic = false;
    OwnedArray<Type> parameter_types;
    if (e.kind() == ExpressionKind::Call &&
        e.called().builtin() != BuiltinId::None &&
        !*builtin_table[static_cast<uint32_t>(e.called().builtin()) - 1]
              .library)
        return builtin_call(e, b);
    if (e.kind() != ExpressionKind::IndirectCall) {
        Function f = e.called();
        /* [expr.const]/13: an immediate invocation is a constant, not a
           call */
        if (f.constexpr_kind() == ConstexprKind::Consteval) {
            refuse(e.where(), "expr.const", "an immediate invocation");
            return b.integer(vir::Type::I32, 0);
        }
        named = f;
        returns = f.return_type();
        variadic = f.parameters().variadic();
        for (Parameter parameter : f.parameters())
            parameter_types.append(parameter.type);
    } else {
        FunctionType f = e.callee_type();
        returns = f.return_type();
        variadic = f.is_variadic();
        for (Type parameter : f.parameter_types())
            parameter_types.append(parameter);
    }
    /* [abi:calls]: scalars, and objects of class type as the target
       classifies them, as the definition is */
    AbiSignature abi;
    bool through_member =
        e.kind() == ExpressionKind::IndirectCall &&
        e.callee().kind() == ExpressionKind::MemberPointerAccess;
    if (through_member && back_end.windows()) {
        refuse(e.where(), "expr.mptr.oper",
               "a call through a pointer to member function of the "
               "Microsoft ABI");
        return b.integer(vir::Type::I32, 0);
    }
    bool member = e.kind() == ExpressionKind::MemberCall ||
                  e.kind() == ExpressionKind::Construct || through_member;
    abi_signature(returns, parameter_types, variadic, member, abi);
    if (!abi.result_passed || !abi.parameters_passed) {
        refuse(e.where(), "abi:calls", "lowering a call of this signature");
        return b.integer(vir::Type::I32, 0);
    }
    bool has_result = abi.has_result;
    Passed &result = abi.result;
    const OwnedArray<Passed> &passed = abi.parameters;
    codegen::gen::Signature &signature = abi.signature;
    /* [expr.call]/7: "The postfix-expression is sequenced before each
       expression in the expression-list" */
    /* [class.this]/1: a member function's object pointer, `this`, comes
       before the parameters ([abi:calls]: an sret pointer is apart from
       them, SPEC-vir.md 9.2) */
    Optional<Value> object_pointer;
    /* [expr.ass]/1: "The right operand is sequenced before the left
       operand" */
    OwnedArray<Value> right;
    Optional<Expression> last;
    if (e.right_first())
        for (auto [argument, type, p] :
             std::views::zip(e.arguments(), parameter_types, passed))
            last = argument;
    if (last)
        argument_pieces(*last, parameter_types[parameter_types.size() - 1],
                        passed[passed.size() - 1], right, b);
    if (e.kind() == ExpressionKind::MemberCall)
        object_pointer = expression(e.object_pointer(), b);
    Value callee;
    if (named && named->is_virtual() && e.kind() == ExpressionKind::MemberCall)
        callee = virtual_callee(*named, *object_pointer, b);
    else if (named)
        callee = b.symbol_address(function_symbol(*named).reference());
    else if (through_member) {
        Value object{};
        callee = member_function_callee(e.callee(), object, b);
        object_pointer = object;
    } else
        callee = expression(e.callee(), b);
    /* [class.ctor]/2: a constructor's object is the one the prvalue
       initializes */
    if (e.kind() == ExpressionKind::Construct)
        object_pointer = *into;
    /* [stmt.return]: a result of class type is made in `into` or a
       temporary, whose address an sret result is passed first
       (SPEC-vir.md 9.2) */
    OwnedArray<Value> arguments;
    Value destination{};
    if (has_result && result.aggregate) {
        destination = into.value_or(Value{});
        if (!into)
            destination = temporary(returns, b);
        if (result.passing.kind == Passing::Kind::Result)
            arguments.append(destination);
    }
    if (object_pointer)
        arguments.append(b.to_piece(*object_pointer, Scalar::Ptr));
    /* [expr.call]/8: "the initialization and destruction of each parameter
       occurs within the context of the calling function" (their order is
       unspecified: left to right here); a parameter of class type is a
       temporary the argument initializes, passed by its pieces or its
       address */
    for (auto [argument, type, p] :
         std::views::zip(e.arguments(), parameter_types, passed)) {
        if (last && argument.index() == last->index()) {
            for (Value piece : right)
                arguments.append(piece);
            continue;
        }
        argument_pieces(argument, type, p, arguments, b);
    }
    if (has_result && result.aggregate) {
        std::array<Value, 4> pieces{};
        b.call(callee, signature, arguments.data(), arguments.size(),
               &result.passing, pieces.data());
        if (result.passing.kind == Passing::Kind::Registers)
            b.store_pieces(result.passing, destination,
                           context.layout(returns)->alignment, pieces.data());
        return destination;
    }
    Scalar result_scalar = Scalar::I32;
    if (has_result)
        result_scalar = result.scalar;
    Value value = b.call(callee, signature, arguments.data(), arguments.size(),
                         result_scalar, has_result);
    if (!has_result)
        return b.integer(vir::Type::I32, 0);
    return b.from_piece(value, result_scalar);
}

/* [basic.link]: a function's symbol, made at its first use: defined in
   this translation unit, or another's */
SymbolAttributes Lowering::asked_of(Declaration entity) const
{
    SymbolAttributes asked;
    if (auto pattern = entity.instantiated_from())
        asked = pattern->symbol_attributes();
    if (auto f = entity.as_function())
        if (auto made = f->specialization())
            if (auto pattern = made->of().pattern())
                asked.merge(pattern->symbol_attributes());
    asked.merge(entity.symbol_attributes());
    return asked;
}

void Lowering::symbol_attributes(Declaration entity, Symbol made)
{
    SymbolAttributes asked = asked_of(entity);
    if (asked == SymbolAttributes())
        return;
    size_t length = 0;
    if (asked.weak)
        back_end.weak(made);
    /* [dcl.align]/5: (less than its type's changes nothing) */
    if (auto v = entity.as_variable(); v && asked.alignment)
        if (auto natural = context.layout(v->type());
            natural && asked.alignment > natural->alignment)
            back_end.align(made, asked.alignment);
    if (asked.used && entity.is_defined())
        back_end.keep(made);
    if (asked.visibility == SymbolVisibility::Hidden)
        back_end.visibility(made, "hidden");
    if (asked.visibility == SymbolVisibility::Protected)
        back_end.visibility(made, "protected");
    if (asked.section) {
        const char *name = context.spelling(*asked.section, &length);
        back_end.section(made, name, length);
    }
    if (asked.target) {
        const char *features = context.spelling(*asked.target, &length);
        back_end.target_features(made, features, length);
    }
    if (entity.is_defined() && (asked.constructor || asked.destructor))
        back_end.run_at(made, asked.constructor, asked.destructor,
                        asked.priority);
}

void Lowering::explicit_instantiation(Function f)
{
    if (symbols[f.index()] || !f.body())
        return;
    OwnedBuffer name;
    Mangler(context, name.get()).symbol(f);
    /* [temp.explicit]/2, [abi:vague]: an explicit instantiation's
       definition is weak; [temp.expl.spec]: an explicit specialization's
       is this unit's alone, unless declared inline */
    Symbol made;
    if (f.explicitly() == Explicitly::Specialized && f.is_inline())
        made = back_end.inline_function(name.data(), name.size());
    else if (f.explicitly() == Explicitly::Specialized)
        made = back_end.defined_function(name.data(), name.size(), false);
    else
        made =
            back_end.explicitly_instantiated_function(name.data(), name.size());
    symbols[f.index()] = made;
    symbol_attributes(f, made);
    inline_used.append(f);
}

Symbol Lowering::function_symbol(Function f)
{
    if (auto made = symbols[f.index()])
        return *made;
    /* a builtin of the C library's is a call of its function */
    if (f.builtin() != BuiltinId::None && !f.symbol_attributes().asm_label) {
        const char *library =
            builtin_table[static_cast<uint32_t>(f.builtin()) - 1].library;
        Symbol made = back_end.declared_function(library, strlen(library));
        symbols[f.index()] = made;
        return made;
    }
    OwnedBuffer name;
    Mangler(context, name.get()).symbol(f);
    Symbol made;
    /* [temp.explicit]/10: another unit's (an explicit instantiation
       declaration's, not instantiated here) */
    /* [impl.clang]: always_inline too, its calls are of the definition here,
       whatever the other unit's: not inlined yet */
    if (inlined_alone(f) && f.body() && f.symbol_attributes().always_inline)
        context.not_yet(f.where(), "ext:gnu_attributes",
                        "a call of a gnu_inline and always_inline function");
    if (f.explicitly() == Explicitly::InstantiatedElsewhere ||
        inlined_alone(f) || !f.body()) {
        made = back_end.declared_function(name.data(), name.size());
        symbol_attributes(f, made);
        symbols[f.index()] = made;
        return made;
    }
    /* [class.mfct]/1: a member function defined in its class is inline,
       emitted where it is used ([dcl.inline]/6); [abi:vague]: an implicit
       instantiation likewise, in each unit that uses it */
    if (defined_where_used(f) || implicitly_instantiated(f)) {
        /* ([basic.link]/3.1: a static one is this unit's alone) */
        if (f.has_internal_linkage())
            made = back_end.defined_function(name.data(), name.size(), true);
        else
            made = back_end.inline_function(name.data(), name.size());
        inline_used.append(f);
    } else {
        made = back_end.defined_function(name.data(), name.size(),
                                         f.has_internal_linkage());
    }
    symbols[f.index()] = made;
    symbol_attributes(f, made);
    return made;
}

/* a variable of static storage duration's symbol: made by variable() or
   static_local(), or, of an extern declaration, at its first read; none
   for another variable */
Optional<Symbol> Lowering::variable_symbol(Variable v)
{
    if (auto made = symbols[v.index()])
        return made;
    if (v.storage_duration() != StorageDuration::Static)
        return none_value;
    /* (one defined after its use, a constexpr one, or, [temp.inst]/7, a
       variable template's specialization, "implicitly instantiated when
       ... referenced"; a static local, where its declaration is) */
    ScopeKind region = v.scope().kind();
    if (v.is_defined() && (region == ScopeKind::Namespace ||
                           region == ScopeKind::Class || v.specialization()))
        variable(v);
    if (v.is_defined())
        return symbols[v.index()];
    OwnedBuffer name;
    Mangler(context, name.get()).symbol(v);
    Optional<Scalar> scalar = scalar_of(v.type());
    if (!scalar) {
        auto layout = context.layout(v.type());
        if (!layout || v.type().as_reference())
            return none_value;
        Symbol declared = back_end.declared_bytes(
            name.data(), name.size(), layout->size, layout->alignment);
        symbols[v.index()] = declared;
        symbol_attributes(v, declared);
        return declared;
    }
    Symbol declared =
        back_end.declared_object(name.data(), name.size(), *scalar);
    symbols[v.index()] = declared;
    symbol_attributes(v, declared);
    return declared;
}

/* [stmt.dcl]/3: a block variable of static storage duration "is
   initialized the first time control passes through its declaration"; a
   constant initialization ([basic.start.static]/2) is done before, so it
   needs no guard.  Its object is local to the object file (no linkage:
   [basic.link]/2.3) */
void Lowering::static_local(Variable v)
{
    if (symbols[v.index()])
        return;
    if (!trivially_destructible(v.type()) && !v.is_constexpr()) {
        refuse(v.where(), "basic.start.term",
               "lowering a variable with a non-trivial destructor");
        return;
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
    /* [dcl.inline]/6: a static local of an inline function "always refers to
       the same object" in every unit, and so an instantiation's
       ([abi:vague]) */
    Function in = *lowered;
    bool shared = !in.has_internal_linkage() &&
                  (defined_where_used(in) || implicitly_instantiated(in) ||
                   in.explicitly() == Explicitly::Instantiated);
    ObjectLinkage linkage = ObjectLinkage::Internal;
    if (v.is_thread_local() && shared)
        linkage = ObjectLinkage::VagueThread;
    else if (v.is_thread_local())
        linkage = ObjectLinkage::InternalThread;
    else if (shared)
        linkage = ObjectLinkage::Vague;
    if (static_object(v, name, linkage)) {
        back_end.keep(*symbols[v.index()]);
        symbol_attributes(v, *symbols[v.index()]);
    } else {
        failed = true;
    }
}

/* a prvalue's value: an int's, or a pointer's */
Value Lowering::expression(Expression e, FunctionBuilder &b)
{
    /* (an assignment's right operand, emitted before its object) */
    if (assignment && assignment->operand == e)
        return assignment->right;
    /* (a pointer to member function's value is its object's address) */
    if (points_to_member_function(e.type()) && held_in_memory(e.type())) {
        Value object = temporary(e.type(), b);
        member_function_pointer(e, object, b);
        return object;
    }
    if (auto known = constant(e)) {
        if (auto scalar = scalar_of(e.type()))
            return constant_value(*scalar, *known, b);
        refuse(e.where(), "basic.fundamental", "a value of this type");
        return b.integer(vir::Type::I32, 0);
    }
    switch (e.kind()) {
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::IndirectCall:
        return call(e, b);
    /* [conv.lval]/3.4: "the object indicated by the glvalue is read" */
    case ExpressionKind::LvalueToRvalue: {
        Optional<Scalar> scalar = scalar_of(e.type());
        if (!scalar) {
            refuse(e.where(), "conv.lval", "reading an object of this type");
            return b.integer(vir::Type::I32, 0);
        }
        /* a constexpr variable's value needs no object */
        if (e.operand().kind() == ExpressionKind::Name) {
            auto variable = e.operand().named().as_variable();
            if (variable &&
                variable->constant_state() == ConstantState::Constant &&
                variable->is_constexpr()) {
                if (*scalar == Scalar::Ptr)
                    return address_value(variable->constant_value(), e.where(),
                                         b);
                return constant_value(
                    *scalar, held_value(e.type(), variable->constant_value()),
                    b);
            }
        }
        if (auto field = designated_bit_field(e.operand()))
            return bit_field_value(*field, address(e.operand(), b),
                                   e.operand().type().is_volatile(), b);
        /* [intro.execution]/7: a volatile object's read is a side
           effect, kept as written */
        Value at = address(e.operand(), b);
        return b.load(
            {.address = at,
             .scalar = *scalar,
             .align = alignment_of(e.operand(), scalar_bytes(*scalar)),
             .is_volatile = e.operand().type().is_volatile()});
    }
    case ExpressionKind::Conversion:
        switch (e.conversion()) {
        /* [conv.ptr]/1: "the null pointer value of that type" */
        case ConversionKind::NullPointer:
            /* (the operand's effects: a call returning std::nullptr_t) */
            if (e.operand().kind() != ExpressionKind::Literal)
                discarded(e.operand(), b);
            if (e.type().as_member_pointer())
                return b.integer(vir::Type::I64, zero_value(e.type()));
            return b.integer(vir::Type::Ptr, 0);
        /* [conv.qual], [conv.ptr]/2: the same address */
        case ConversionKind::Qualification:
        case ConversionKind::Identity:
        case ConversionKind::FunctionPointer:
        case ConversionKind::PointerToVoid:
            return expression(e.operand(), b);
        /* [conv.array]/1: "a pointer to the first element"; [conv.func]/1:
           "a pointer to the function": the glvalue's address */
        case ConversionKind::ArrayToPointer:
        case ConversionKind::FunctionToPointer:
            return address(e.operand(), b);
        case ConversionKind::IntegralPromotion:
        case ConversionKind::Integral:
        case ConversionKind::Boolean:
        case ConversionKind::FloatingPromotion:
        case ConversionKind::FloatingConversion:
        case ConversionKind::FloatingIntegral:
            return arithmetic_conversion(e, b);
        /* (a void value is only discarded: lowered by discarded()) */
        case ConversionKind::ToVoid:
            break;
        case ConversionKind::DerivedToBase:
            return derived_to_base_pointer(e, b);
        case ConversionKind::MemberOfBase:
        case ConversionKind::MemberOfDerived:
            return converted_data_member(e, b);
        }
        break;
    /* [expr.unary.op]/3: the operand's address */
    case ExpressionKind::AddressOf:
        return address(e.operand(), b);
    case ExpressionKind::BitCast:
        return bit_cast(e, b);
    case ExpressionKind::Binary:
        return binary(e, b);
    case ExpressionKind::Unary:
        return unary(e, b);
    case ExpressionKind::Logical:
        return logical(e, b);
    /* [expr.post.incr]/1: "The value computation of the ++ expression is
       sequenced before the modification of the operand object" */
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::Dependent:
    case ExpressionKind::UnresolvedName:
    case ExpressionKind::DependentMember:
    case ExpressionKind::DependentScopeName:
    case ExpressionKind::VariableTemplateId:
    case ExpressionKind::Requires:
    case ExpressionKind::Requirement:
        VBUG("a template's dependent expression lowered");
    case ExpressionKind::PostIncrement:
        (void)assign(e.operand(), b);
        return last_old_left.value_or(Value{});
    case ExpressionKind::Conditional:
        return conditional(e, false, b);
    case ExpressionKind::Comma:
        discarded(e.left(), b);
        return expression(e.right(), b);
    /* [class.this]/1: the object pointer the function was called with */
    case ExpressionKind::This:
        return *this_value;
    /* [meta.const.eval]: false where the value is computed at run time
       (every other trait is a constant) */
    case ExpressionKind::TypeTrait:
        if (e.trait() == TypeTraitKind::IsConstantEvaluated)
            return constant_value(Scalar::Bool, 0, b);
        break;
    /* [expr.const]/13: (an arithmetic one is folded above) */
    case ExpressionKind::Constant:
        return address_value(e.constant(), e.where(), b);
    /* [expr.ass]/6: E1's value, read once by its assignment */
    case ExpressionKind::Assigned:
        if (assignment && assignment->old_left)
            return *assignment->old_left;
        break;
    case ExpressionKind::Literal:
    case ExpressionKind::StringLiteral:
    case ExpressionKind::Name:
    /* (a constant: above) */
    case ExpressionKind::MemberAddress:
    case ExpressionKind::MemberPointerAccess:
    case ExpressionKind::Materialize:
    case ExpressionKind::Construct:
    case ExpressionKind::ValueInitialize:
    case ExpressionKind::Aggregate:
    case ExpressionKind::Indirection:
    case ExpressionKind::Member:
    case ExpressionKind::Assignment:
    case ExpressionKind::Noexcept:
    case ExpressionKind::ConstantProbe:
    case ExpressionKind::Enumerator:
    case ExpressionKind::SizeOf:
    case ExpressionKind::OffsetOf:
        break;
    }
    refuse(e.where(), "expr", "lowering this prvalue");
    return b.integer(vir::Type::I32, 0);
}

void Lowering::evaluated_on_one_path(uint32_t mark, Location at)
{
    if (live.size() != mark)
        refuse(at, "class.temporary",
               "a temporary of a conditionally evaluated operand");
}

Value Lowering::logical(Expression e, FunctionBuilder &b)
{
    using codegen::gen::Label;
    codegen::gen::Place result{
        .address = b.slot(1, 1), .scalar = Scalar::Bool, .align = 1};
    Value left = expression(e.left(), b);
    Label right = b.label();
    Label decided = b.label();
    Label joined = b.label();
    if (e.is_logical_and())
        b.branch_if(left, right, decided);
    else
        b.branch_if(left, decided, right);
    b.place(right);
    uint32_t mark = live.size();
    b.store(result, expression(e.right(), b));
    evaluated_on_one_path(mark, e.right().where());
    b.branch(joined);
    b.place(decided);
    b.store(result, b.integer(vir::Type::I32,
                              static_cast<int64_t>(!e.is_logical_and())));
    b.branch(joined);
    b.place(joined);
    return b.load(result);
}

Value Lowering::conditional(Expression e, bool glvalue, FunctionBuilder &b)
{
    using codegen::gen::Label;
    Optional<Scalar> scalar = Scalar::Ptr;
    if (!glvalue)
        scalar = scalar_of(e.type());
    if (!scalar) {
        refuse(e.where(), "expr.cond", "lowering a conditional of this type");
        return b.integer(vir::Type::I32, 0);
    }
    codegen::gen::Place result{
        .address = b.slot(scalar_bytes(*scalar), scalar_bytes(*scalar)),
        .scalar = *scalar,
        .align = scalar_bytes(*scalar)};
    Value condition = expression(e.condition(), b);
    Label if_true = b.label();
    Label if_false = b.label();
    Label joined = b.label();
    b.branch_if(condition, if_true, if_false);
    for (bool first : {true, false}) {
        Expression operand = e.if_false();
        if (first)
            operand = e.if_true();
        if (first)
            b.place(if_true);
        else
            b.place(if_false);
        uint32_t mark = live.size();
        Value value;
        if (glvalue)
            value = address(operand, b);
        else
            value = expression(operand, b);
        evaluated_on_one_path(mark, operand.where());
        b.store(result, value);
        b.branch(joined);
    }
    b.place(joined);
    return b.load(result);
}

void Lowering::discarded_conditional(Expression e, FunctionBuilder &b)
{
    using codegen::gen::Label;
    Value condition = expression(e.condition(), b);
    Label if_true = b.label();
    Label if_false = b.label();
    Label joined = b.label();
    b.branch_if(condition, if_true, if_false);
    b.place(if_true);
    uint32_t mark = live.size();
    discarded(e.if_true(), b);
    evaluated_on_one_path(mark, e.if_true().where());
    b.branch(joined);
    b.place(if_false);
    discarded(e.if_false(), b);
    evaluated_on_one_path(mark, e.if_false().where());
    b.branch(joined);
    b.place(joined);
}

/* [expr.unary.op]/7-/10: +, -, ! and ~ of the (promoted) operand's
   value */
Value Lowering::unary(Expression e, FunctionBuilder &b)
{
    using codegen::gen::Binary;
    Optional<Scalar> scalar = scalar_of(e.operand().type());
    if (!scalar) {
        refuse(e.where(), "expr.unary.op", "lowering an operator of this type");
        return b.integer(vir::Type::I32, 0);
    }
    Value value = expression(e.operand(), b);
    vir::Type type = codegen::gen::scalar_type(*scalar);
    switch (e.unary_operator()) {
    case UnaryOperator::Plus:
        return value;
    /* /8: "The negative of an unsigned quantity is computed by subtracting
       its value from 2^n" (a signed one's out of range is undefined) */
    case UnaryOperator::Minus: {
        /* (a floating-point value's: its sign flipped, -0.0 of 0.0) */
        if (codegen::gen::scalar_is_float(*scalar))
            return b.negate(value);
        bool is_signed = context.is_signed(e.type().representation());
        return b.binary(codegen::gen::Binary::Sub, b.integer(type, 0), value,
                        is_signed, is_signed);
    }
    case UnaryOperator::Complement:
        return b.binary(codegen::gen::Binary::Xor, value, b.integer(type, -1),
                        false, false);
    case UnaryOperator::Not:
        return b.compare(codegen::gen::Compare::Eq, value, b.integer(type, 0),
                         false);
    }
    return value;
}

/* [expr.mul] to [expr.or]: the operation on the operands' values, in
   their (common) type; a comparison's is 0 or 1 */
/* [expr.add]/4: a pointer plus or minus an integer J points J elements
   on; /5: two pointers' difference is the number of elements between
   them; [expr.rel], [expr.eq]: pointers compare as addresses */
Value Lowering::pointer_binary(Expression e, FunctionBuilder &b)
{
    using codegen::gen::Binary;
    using codegen::gen::Compare;
    Value left = expression(e.left(), b);
    Value right = expression(e.right(), b);
    BinaryOperator op = e.binary_operator();
    if (op != BinaryOperator::Add && op != BinaryOperator::Subtract) {
        Compare compare = Compare::Eq;
        switch (op) {
        case BinaryOperator::Less:
            compare = Compare::Lt;
            break;
        case BinaryOperator::Greater:
            compare = Compare::Gt;
            break;
        case BinaryOperator::LessEqual:
            compare = Compare::Le;
            break;
        case BinaryOperator::GreaterEqual:
            compare = Compare::Ge;
            break;
        case BinaryOperator::NotEqual:
            compare = Compare::Ne;
            break;
        default:
            break;
        }
        return b.compare(compare, left, right, false);
    }
    Type pointee = e.left().type().unqualified().as_pointer()->pointee();
    auto size = static_cast<int64_t>(context.layout(pointee)->size);
    Value scale = b.integer(vir::Type::I64, size);
    if (e.right().type().as_pointer()) {
        Value bytes = b.difference(left, right);
        return b.binary(Binary::Div, bytes, scale, true, false);
    }
    Value bytes = b.binary(Binary::Mul, right, scale, true, true);
    if (op == BinaryOperator::Subtract)
        bytes = b.negate(bytes);
    return b.offset(left, bytes);
}

Value Lowering::binary(Expression e, FunctionBuilder &b)
{
    using codegen::gen::Binary;
    using codegen::gen::Compare;
    if (e.left().type().as_pointer() || e.right().type().as_pointer())
        return pointer_binary(e, b);
    if (e.left().type().as_member_pointer() && !back_end.windows())
        return member_pointers_compared(e, b);
    Type operands = e.left().type().unqualified();
    if (!scalar_of(operands) || !scalar_of(e.right().type()) ||
        !scalar_of(e.type())) {
        refuse(e.where(), "expr", "lowering an operator of this type");
        return b.integer(vir::Type::I32, 0);
    }
    bool is_signed = context.is_signed(operands.representation());
    Value left = expression(e.left(), b);
    Value right = expression(e.right(), b);
    struct Operation {
        bool compares;
        Binary binary;
        Compare compare;
    };
    static constexpr std::array operations = {
        Operation{.compares = false,
                  .binary = Binary::Mul,
                  .compare = Compare::Eq}, /* Multiply */
        Operation{.compares = false,
                  .binary = Binary::Div,
                  .compare = Compare::Eq}, /* Divide */
        Operation{.compares = false,
                  .binary = Binary::Rem,
                  .compare = Compare::Eq}, /* Remainder */
        Operation{.compares = false,
                  .binary = Binary::Add,
                  .compare = Compare::Eq}, /* Add */
        Operation{.compares = false,
                  .binary = Binary::Sub,
                  .compare = Compare::Eq}, /* Subtract */
        Operation{.compares = false,
                  .binary = Binary::Shl,
                  .compare = Compare::Eq}, /* ShiftLeft */
        Operation{.compares = false,
                  .binary = Binary::Shr,
                  .compare = Compare::Eq}, /* ShiftRight */
        Operation{.compares = true,
                  .binary = Binary::Add,
                  .compare = Compare::Lt}, /* Less */
        Operation{.compares = true,
                  .binary = Binary::Add,
                  .compare = Compare::Gt}, /* Greater */
        Operation{.compares = true,
                  .binary = Binary::Add,
                  .compare = Compare::Le}, /* LessEqual */
        Operation{.compares = true,
                  .binary = Binary::Add,
                  .compare = Compare::Ge}, /* GreaterEqual */
        Operation{.compares = true,
                  .binary = Binary::Add,
                  .compare = Compare::Eq}, /* Equal */
        Operation{.compares = true,
                  .binary = Binary::Add,
                  .compare = Compare::Ne}, /* NotEqual */
        Operation{.compares = false,
                  .binary = Binary::And,
                  .compare = Compare::Eq}, /* BitAnd */
        Operation{.compares = false,
                  .binary = Binary::Xor,
                  .compare = Compare::Eq}, /* BitXor */
        Operation{.compares = false,
                  .binary = Binary::Or,
                  .compare = Compare::Eq}, /* BitOr */
    };
    const Operation &o = operations[static_cast<size_t>(e.binary_operator())];
    if (o.compares)
        return b.compare(o.compare, left, right, is_signed);
    /* a shift's right operand has its own type: the left one's width */
    if (o.binary == Binary::Shl || o.binary == Binary::Shr)
        right = b.convert(right, *scalar_of(e.right().type()),
                          *scalar_of(operands));
    /* [expr.pre]/4: a signed result out of its type's range is undefined
       (no signed wrap); a shift's is defined ([expr.shift]/2) */
    bool no_signed_wrap =
        is_signed && (o.binary == Binary::Add || o.binary == Binary::Sub ||
                      o.binary == Binary::Mul);
    return b.binary(o.binary, left, right, is_signed, no_signed_wrap);
}

/* [conv.prom], [conv.integral]: the operand's value extended or
   truncated to the destination's scalar; [conv.bool]/1: "A zero value,
   null pointer value, or null member pointer value is converted to
   false; any other value is converted to true" */
Value Lowering::arithmetic_conversion(Expression e, FunctionBuilder &b)
{
    if (e.operand().type().as_member_pointer() && !back_end.windows())
        return member_pointer_test(e.operand(), b);
    Optional<Scalar> from = scalar_of(e.operand().type());
    Optional<Scalar> to = scalar_of(e.type());
    /* a constant of a type with no scalar (__int128) converted to one
       that has: its value */
    if (!from && to) {
        if (auto known = constant(e))
            return constant_value(*to, *known, b);
    }
    if (!from || !to) {
        refuse(e.where(), "conv", "lowering a conversion of this type");
        /* (a placeholder of the type its user expects) */
        if (to)
            return constant_value(*to, 0, b);
        return b.integer(vir::Type::I32, 0);
    }
    Value value = expression(e.operand(), b);
    if (e.conversion() == ConversionKind::Boolean) {
        Value zero = constant_value(*from, 0, b);
        return b.compare(codegen::gen::Compare::Ne, value, zero, false);
    }
    return b.convert(value, *from, *to);
}

/* [lex.string]/12: the string-literal's object: its code units and a '\0',
   each of the character type's size */
Symbol Lowering::string_symbol(Expression literal)
{
    StringUnits units = literal.string_units();
    auto size = static_cast<uint8_t>(
        context.layout(literal.type().as_array()->element())->size);
    OwnedArray<uint8_t> bytes;
    bytes.resize((static_cast<size_t>(units.count) + 1) * size);
    for (uint32_t i = 0; i < units.count; i++) {
        uint32_t unit = context.code_unit(units, i);
        /* little-endian, as the targets are */
        for (uint8_t b = 0; b < size; b++)
            bytes[static_cast<size_t>(i) * size + b] =
                static_cast<uint8_t>(unit >> (8 * b));
    }
    return back_end.string_literal(bytes.data(), units.count + 1, size);
}

/* [ext:gnu_attributes], [cpp.pragma]: what a packed class's member is
   known to be aligned to, at most the `wanted` its type asks for */
uint32_t Lowering::alignment_in(DataMember member, uint32_t wanted)
{
    uint64_t offset = member.offset();
    if (offset)
        wanted = static_cast<uint32_t>(
            std::min<uint64_t>(wanted, offset & (~offset + 1)));
    if (auto owner = member.scope().owner())
        if (auto of = owner->as_class())
            wanted = std::min(wanted, of->alignment());
    return wanted;
}

/* a member object initialized as its type is laid out: with moves of
   vector registers that trap on an address less than 16 aligned */
void Lowering::aligned_object(DataMember member)
{
    auto layout = context.layout(member.type());
    if (layout && layout->alignment >= 16 &&
        alignment_in(member, layout->alignment) < 16)
        refuse(member.where(), "ext:gnu_attributes",
               "lowering the initialization of a packed member of this type");
}

/* the alignment of the object a glvalue designates, `wanted` unless it is
   a subobject of a packed class's object */
uint32_t Lowering::alignment_of(Expression e, uint32_t wanted)
{
    switch (e.kind()) {
    case ExpressionKind::Member:
        return std::min(alignment_in(e.accessed_member(), wanted),
                        alignment_of(e.object(), wanted));
    case ExpressionKind::Assignment:
        return alignment_of(e.assigned_object(), wanted);
    case ExpressionKind::Comma:
        return alignment_of(e.right(), wanted);
    case ExpressionKind::Conversion:
        if (e.conversion() == ConversionKind::DerivedToBase ||
            e.conversion() == ConversionKind::ArrayToPointer)
            return alignment_of(e.operand(), wanted);
        return wanted;
    /* [expr.sub]/1: an element of an array member; *&member */
    case ExpressionKind::Indirection:
    case ExpressionKind::AddressOf:
        return alignment_of(e.operand(), wanted);
    case ExpressionKind::Binary:
        if (e.left().type().as_pointer())
            return alignment_of(e.left(), wanted);
        if (e.right().type().as_pointer())
            return alignment_of(e.right(), wanted);
        return wanted;
    default:
        return wanted;
    }
}

/* [basic.lval]/1.1: a glvalue's object or function, as its address */
Value Lowering::address(Expression e, FunctionBuilder &b)
{
    switch (e.kind()) {
    case ExpressionKind::Name: {
        auto variable = e.named().as_variable();
        if (!variable) {
            Function function = *e.named().as_function();
            return b.symbol_address(function_symbol(function).reference());
        }
        /* [expr.const]/4: a reference with constant initialization names
           what it refers to, its own object unread */
        bool lasting =
            variable->is_constexpr() ||
            (!variable->is_thread_local() &&
             variable->storage_duration() == StorageDuration::Static);
        if (variable->type().as_reference() && lasting &&
            variable->constant_state() == ConstantState::Constant)
            return address_value(variable->constant_value(), e.where(), b);
        Value at = variable_address(*variable, e.where(), b);
        /* [dcl.ref]: a reference's object holds the address of the one it
           refers to */
        if (variable->type().as_reference())
            return b.load({.address = at,
                           .scalar = Scalar::Ptr,
                           .align = scalar_bytes(Scalar::Ptr)});
        return at;
    }
    /* [lex.string]/13: an object of static storage duration */
    case ExpressionKind::StringLiteral:
        return b.symbol_address(string_symbol(e).reference());
    /* [expr.unary.op]/1: the object the pointer points to */
    case ExpressionKind::Indirection:
        return expression(e.operand(), b);
    /* [expr.ref]/6.2: the member subobject, at its offset in the object
       ([abi:class-types]) */
    case ExpressionKind::Member: {
        Value object = address(e.object(), b);
        uint64_t offset = e.accessed_member().offset();
        Value at = object;
        if (offset)
            at = b.offset(object, static_cast<int64_t>(offset));
        /* [dcl.ref]: a reference member holds the address of the object
           it refers to */
        if (e.accessed_member().type().as_reference())
            return b.load(
                {.address = at,
                 .scalar = Scalar::Ptr,
                 .align = alignment_of(e, scalar_bytes(Scalar::Ptr))});
        return at;
    }
    /* [expr.call]/14: a call of a function returning a reference is an
       lvalue: the address it returns */
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::IndirectCall:
        return call(e, b);
    /* [expr.ass]/1: "their result is an lvalue referring to the left
       operand" */
    case ExpressionKind::Assignment:
        return assign(e, b);
    /* [class.derived]/2: a base class subobject, at its offset
       ([abi:class-types]) */
    case ExpressionKind::Conversion:
        if (e.conversion() == ConversionKind::DerivedToBase) {
            Value object = address(e.operand(), b);
            uint64_t offset = e.operand()
                                  .type()
                                  .as_class()
                                  ->find_base(*e.type().as_class())
                                  .first_offset;
            if (!offset)
                return object;
            return b.offset(object, static_cast<int64_t>(offset));
        }
        break;
    /* [conv.rval]: a temporary the prvalue initializes */
    case ExpressionKind::Materialize: {
        Value object = temporary(e.type(), b);
        initialize_object(e.operand(), object, b);
        /* [class.temporary]/4: "Temporary objects are destroyed as the
           last step in evaluating the full-expression ... that (lexically)
           contains the point where they were created": the statement's
           end_full_expression */
        if (auto c = e.type().as_class(); c && c->has_nontrivial_destructor())
            live.append({.of = *c, .at = object});
        return object;
    }
    /* [expr.mptr.oper]/2 (of a member function, only called: call()) */
    case ExpressionKind::MemberPointerAccess:
        return member_through_pointer(e, b);
    case ExpressionKind::MemberAddress:
    case ExpressionKind::Constant:
        return address_value(e.constant(), e.where(), b);
    case ExpressionKind::BitCast:
    case ExpressionKind::Assigned:
    case ExpressionKind::This:
    case ExpressionKind::TypeTrait:
    case ExpressionKind::Noexcept:
    case ExpressionKind::ConstantProbe:
    case ExpressionKind::Enumerator:
    case ExpressionKind::SizeOf:
    case ExpressionKind::OffsetOf:
    case ExpressionKind::Literal:
    case ExpressionKind::LvalueToRvalue:
    case ExpressionKind::Construct:
    case ExpressionKind::ValueInitialize:
    case ExpressionKind::Aggregate:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Binary:
    case ExpressionKind::Unary:
    case ExpressionKind::Logical:
    case ExpressionKind::TemplateParameterValue:
    case ExpressionKind::Dependent:
    case ExpressionKind::UnresolvedName:
    case ExpressionKind::DependentMember:
    case ExpressionKind::DependentScopeName:
    case ExpressionKind::VariableTemplateId:
    case ExpressionKind::Requires:
    case ExpressionKind::Requirement:
        VBUG("a template's dependent expression lowered");
    case ExpressionKind::PostIncrement:
        break;
    /* [expr.comma]/1: the right operand's object; [expr.cond]/7.1: the
       chosen operand's */
    case ExpressionKind::Comma:
        discarded(e.left(), b);
        return address(e.right(), b);
    case ExpressionKind::Conditional:
        return conditional(e, true, b);
    }
    refuse(e.where(), "basic.lval", "lowering this glvalue");
    return b.integer(vir::Type::Ptr, 0);
}

/* [expr.ass]/2: the left operand's object given the right operand's
   value; /6: of E1 op= E2, E1 evaluated once (its address), and read for
   E1 op E2; the left operand's address */
Value Lowering::assign(Expression e, FunctionBuilder &b)
{
    Expression object = e.assigned_object();
    /* [class.copy.assign]/12: of a class, its trivial copy assignment,
       whose parameter is a reference ([class.copy.assign]/2): the right
       operand is evaluated first to the object the reference binds to,
       then the left; the bytes are read only by the copy after both (a
       left operand that changes the right object, as a call may, is
       seen) */
    if (object.type().as_class()) {
        ObjectLayout layout = *context.layout(object.type());
        /* (the analysis bound the parameter: the value is the glvalue,
           a materialized temporary of a prvalue among them) */
        Value right = address(e.assigned_value(), b);
        Value left = address(object, b);
        /* [class.copy.assign]/12: the subobjects, not the virtual table
           pointer: the left object's dynamic type stays */
        if (object.type().as_class()->is_polymorphic()) {
            b.copy(b.offset(left, 8), 8, b.offset(right, 8), 8,
                   layout.size - 8);
            return left;
        }
        b.copy(left, alignment_of(object, layout.alignment), right,
               alignment_of(e.assigned_value(), layout.alignment), layout.size);
        return left;
    }
    /* (two words: the right operand's kept apart until the object is
       known, as a scalar's value is) */
    if (points_to_member_function(object.type()) &&
        held_in_memory(object.type())) {
        Value right = expression(e.assigned_operand(), b);
        Value left = address(object, b);
        Restore<Optional<AssignmentState>> active(
            assignment,
            AssignmentState{.operand = e.assigned_operand(), .right = right});
        member_function_pointer(e.assigned_value(), left, b);
        return left;
    }
    Optional<Scalar> scalar = scalar_of(object.type());
    if (!scalar) {
        refuse(e.where(), "expr.ass", "lowering an assignment of this type");
        return b.integer(vir::Type::Ptr, 0);
    }
    /* [class.bit]: a bit-field's unit is read, its bits replaced, and
       written (the same order of evaluation as below) */
    if (auto field = designated_bit_field(object)) {
        bool is_volatile = object.type().is_volatile();
        Value right = expression(e.assigned_operand(), b);
        Value unit = address(object, b);
        Optional<Value> old_left;
        if (e.compound_operator())
            old_left = bit_field_value(*field, unit, is_volatile, b);
        last_old_left = old_left;
        Restore<Optional<AssignmentState>> active(
            assignment, AssignmentState{.operand = e.assigned_operand(),
                                        .right = right,
                                        .old_left = old_left});
        Value value = expression(e.assigned_value(), b);
        store_bit_field(*field, unit, value, is_volatile, b);
        return unit;
    }
    /* [expr.ass]/1: "The right operand is sequenced before the left
       operand"; "the assignment is sequenced after the value computation
       of the right and left operands": the right operand's value, then
       the object, then of E1 op= E2 E1's value and the operation */
    Value right = expression(e.assigned_operand(), b);
    const codegen::gen::Place access = {
        .address = address(object, b),
        .scalar = *scalar,
        .align = alignment_of(object, scalar_bytes(*scalar)),
        .is_volatile = object.type().is_volatile()};
    Optional<Value> old_left;
    if (e.compound_operator())
        old_left = b.load(access);
    last_old_left = old_left;
    Restore<Optional<AssignmentState>> active(
        assignment, AssignmentState{.operand = e.assigned_operand(),
                                    .right = right,
                                    .old_left = old_left});
    Value value = expression(e.assigned_value(), b);
    b.store(access, value);
    return access.address;
}

/* [abi:class-types]: a bit-field's bits in the unit of its type, from
   bit_shift(): the unit shifted left to put its last bit at the top, then
   right (arithmetically when the type is signed) to put its first at the
   bottom */
Value Lowering::bit_field_value(DataMember field, Value unit, bool is_volatile,
                                FunctionBuilder &b)
{
    Scalar scalar = *scalar_of(field.type());
    vir::Type t = codegen::gen::scalar_type(scalar);
    /* (the shifts are of the value's type: a unit narrower than int is
       loaded extended to i32, its bits above the unit's not zero) */
    uint32_t bits = 32;
    if (t == vir::Type::I64)
        bits = 64;
    Value v = b.load({.address = unit,
                      .scalar = scalar,
                      .align = scalar_bytes(scalar),
                      .is_volatile = is_volatile});
    uint32_t above = bits - field.bit_shift() - field.bit_width();
    if (above)
        v = b.binary(codegen::gen::Binary::Shl, v, b.integer(t, above), false,
                     false);
    uint32_t below = bits - field.bit_width();
    if (below)
        v = b.binary(codegen::gen::Binary::Shr, v, b.integer(t, below),
                     context.is_signed(field.type().representation()), false);
    return v;
}

/* [expr.ass]/2, [conv.integral]/3: the value's low bit_width() bits put in
   the unit's, the others kept */
void Lowering::store_bit_field(DataMember field, Value unit, Value value,
                               bool is_volatile, FunctionBuilder &b)
{
    Scalar scalar = *scalar_of(field.type());
    vir::Type t = codegen::gen::scalar_type(scalar);
    const codegen::gen::Place access = {.address = unit,
                                        .scalar = scalar,
                                        .align = scalar_bytes(scalar),
                                        .is_volatile = is_volatile};
    uint64_t ones = ~uint64_t{0};
    if (field.bit_width() < 64)
        ones = (uint64_t{1} << field.bit_width()) - 1;
    uint64_t mask = ones << field.bit_shift();
    /* (the unit's bits alone) */
    uint64_t unit_bits = ~uint64_t{0};
    if (scalar_bytes(scalar) < 8)
        unit_bits = (uint64_t{1} << (scalar_bytes(scalar) * 8)) - 1;
    Value placed = value;
    if (field.bit_shift())
        placed = b.binary(codegen::gen::Binary::Shl, placed,
                          b.integer(t, field.bit_shift()), false, false);
    placed = b.binary(codegen::gen::Binary::And, placed,
                      b.integer(t, static_cast<int64_t>(mask)), false, false);
    Value old = b.load(access);
    Value kept = b.binary(codegen::gen::Binary::And, old,
                          b.integer(t, static_cast<int64_t>(~mask & unit_bits)),
                          false, false);
    b.store(access,
            b.binary(codegen::gen::Binary::Or, kept, placed, false, false));
}

/* [conv.ptr]/3: "The null pointer value is converted to the null pointer
   value of the destination type"; another pointer to its base class
   subobject, at its offset (`this`, never null, needs no test) */
Value Lowering::derived_to_base_pointer(Expression e, FunctionBuilder &b)
{
    Value pointer = expression(e.operand(), b);
    Class derived = *e.operand().type().as_pointer()->pointee().as_class();
    Class base = *e.type().as_pointer()->pointee().as_class();
    auto offset = static_cast<int64_t>(derived.find_base(base).first_offset);
    if (!offset)
        return pointer;
    if (e.operand().kind() == ExpressionKind::This)
        return b.offset(pointer, offset);
    Value result = b.slot(8, 8);
    const codegen::gen::Place place = {.address = result,
                                       .scalar = Scalar::Ptr,
                                       .align = scalar_bytes(Scalar::Ptr)};
    b.store(place, pointer);
    codegen::gen::Label adjust = b.label();
    codegen::gen::Label done_ = b.label();
    b.branch_if(b.compare(codegen::gen::Compare::Ne, pointer,
                          b.integer(vir::Type::Ptr, 0), false),
                adjust, done_);
    b.place(adjust);
    b.store(place, b.offset(pointer, offset));
    b.branch(done_);
    b.place(done_);
    return b.load(place);
}

/* a variable's object: a local's slot, or a symbol's address */
Value Lowering::variable_address(Variable v, Location at, FunctionBuilder &b)
{
    if (auto slot = locals[v.index()])
        return *slot;
    if (v.is_thread_local() && !v.is_defined()) {
        refuse(at, "basic.stc.thread",
               "a thread_local variable defined elsewhere");
        return b.integer(vir::Type::Ptr, 0);
    }
    auto symbol = variable_symbol(v);
    if (symbol && v.is_thread_local())
        return back_end.thread_address(*symbol, b);
    if (symbol)
        return b.symbol_address(symbol->reference());
    /* (why it has none was reported with its definition) */
    if (v.specialization()) {
        failed = true;
        return b.integer(vir::Type::Ptr, 0);
    }
    /* (as static_object() has reported) */
    if (v.storage_duration() == StorageDuration::Static) {
        failed = true;
        return b.integer(vir::Type::Ptr, 0);
    }
    refuse(at, "abi:calls",
           "reading a parameter of a function whose parameters are not all "
           "scalars");
    return b.integer(vir::Type::Ptr, 0);
}

/* a refusal in a function's body: the function is not emitted */
void Lowering::refuse(Location at, const char *subclause, const char *what)
{
    context.not_yet(at, subclause, what);
    failed = true;
}

} // namespace cplusplus::sema2
