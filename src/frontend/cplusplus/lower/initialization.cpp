/* initialization.cpp: initialization: of an object from its initializer, temporaries, full-expressions, references, initializer lists (lower-internal.h) */
#include <array>
#include "lower-internal.h"

namespace cplusplus::lowering
{

bool CLowering::empty_object(QualifiedType t) const
{
    const struct Type &r = record(t);
    return r.kind == Type::Kind::ClassType && analysis.empty_class(r.entity);
}

uint32_t CLowering::result_node(cc::AstQualifiedType t)
{
    if (result_local)
        return c_variable(c, result_local, t);
    return make(cc::AstNodeResultObject, t, 0, 0, 0, 0, cc::AstNodeFlagLvalue);
}

uint32_t CLowering::store(cc::AstQualifiedType t, QualifiedType object_type,
                          uint32_t object, uint32_t value)
{
    /* [class.copy.elision]/1, [abi:calls]: a class passed by address is
       built where it ends up, a call's result too */
    if (result_in_memory(object_type)) {
        /* (the call may follow, as comma operands, what is held for it) */
        OwnedArray<uint32_t> before;
        uint32_t made = value;
        while (cc::ast_builder_ast(c)->nodes[made].op == cc::AstNodeComma) {
            before.append(cc::ast_builder_ast(c)->nodes[made].a);
            made = cc::ast_builder_ast(c)->nodes[made].b;
        }
        if (cc::ast_builder_node_is_call(c, made)) {
            uint32_t into =
                make(cc::AstNodeCallInto, void_type, object, made, 0, 0, 0);
            for (size_t i = before.size(); i; i--)
                into = comma(void_type, before[i - 1], into);
            return into;
        }
    }
    /* an empty class has no value: its byte may be another member's
       ([[no_unique_address]], an empty base) */
    if (empty_object(object_type))
        return comma(void_type, cast(value, void_type, cc::AstCastVoid),
                     cast(object, void_type, cc::AstCastVoid));
    return assign(t, object, value);
}

/* the initializer n of an object: a prvalue there initializes the object
   itself ([dcl.init]/17.6.1) */
uint32_t CLowering::initializer(SemanticIndex n)
{
    SemanticIndex outer = result_object;
    result_object = n;
    uint32_t lowered = expression(n);
    result_object = outer;
    return lowered;
}

/* the address this function's caller passed for the parameter item names,
   handed on as the argument of the parameter type parameter */
uint32_t CLowering::handed_on_argument(const SemanticNode &item,
                                       QualifiedType parameter, TokenIndex at)
{
    uint32_t s = symbol(item.entity_a(), at);
    if (!s)
        return 0;
    cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagUsed);
    return c_variable(c, s, parameter_type(parameter, at));
}

uint32_t CLowering::construct_at(const SemanticNode &n, uint32_t object,
                                 uint32_t vtt, TokenIndex at)
{
    OwnedArray<uint32_t> arguments;
    NodeList items = analysis.semantics.nodes(
        n.as<SemanticNode::Kind::Construct>().arguments_first());
    /* [abi:calls]: a class parameter passed by address is a temporary the
       caller constructs and destroys at the end of the full-expression */
    QualifiedType function_type = analysis.entity_table[n.entity_b()].type;
    const struct Type &ft = record(function_type);
    CheckedSpan<const QualifiedType> parameters =
        analysis.type_table.parameters(function_type.unqualified());
    size_t guarded = handed_guards.size();
    for (uint32_t i = 0;
         i < n.as<SemanticNode::Kind::Construct>().arguments_count(); i++) {
        uint32_t a = 0;
        const SemanticNode &item = node(items[i]);
        if (item.kind == SemanticNode::Kind::Entity && item.op) {
            a = handed_on_argument(item, parameters[i], at);
        } else if (i < ft.parameter_count && collecting &&
                   nontrivial_object(parameters[i]))
            a = class_argument(items[i], parameters[i], at);
        else
            a = expression(items[i]);
        if (!a)
            return 0;
        arguments.append(a);
    }
    /* [class.copy.ctor]/11: an implicit copy or move constructor of a
       trivially copyable class, an entity only because a constructor
       template is declared beside it (/6), copies the object's bytes where
       it is called: no function of its own */
    if (n.as<SemanticNode::Kind::Construct>().arguments_count() == 1 &&
        analysis.entity_table[n.entity_b()].implicit &&
        ft.parameter_count == 1 && !vtt) {
        const struct Type &p0 = record(parameters[0]);
        EntityIndex klass = analysis.entity_table[n.entity_b()].enclosing;
        /* [class.copy.ctor]/11: a copy constructor's triviality is its own:
           X(const X&) = default beside a user-provided X(X&&) is trivial */
        bool bytes_copied = analysis.trivial_copy_constructor(klass);
        if (p0.kind == Type::Kind::LvalueReference)
            bytes_copied = analysis.copy_copies_bytes(klass);
        if ((p0.kind == Type::Kind::LvalueReference ||
             p0.kind == Type::Kind::RvalueReference) &&
            record(p0.operand).kind == Type::Kind::ClassType &&
            record(p0.operand).entity == klass && bytes_copied) {
            cc::AstQualifiedType t = ast_unqualified_type(type_of(object));
            /* [intro.object]/8: an empty class's byte may be another
               member's ([[no_unique_address]], libc++'s unique_ptr
               deleter over its pointer): nothing to copy */
            if (analysis.empty_class(klass))
                return comma(void_type,
                             cast(arguments[0], void_type, cc::AstCastVoid),
                             cast(object, void_type, cc::AstCastVoid));
            return assign(t, object, dereference(arguments[0], t));
        }
    }
    uint32_t before = hand_over_arguments(guarded, arguments);
    uint32_t call = special_call(
        n.entity_b(), address_of(object, pointer_to(type_of(object))),
        {arguments.data(),
         n.as<SemanticNode::Kind::Construct>().arguments_count()},
        at, vtt);
    if (call && before)
        call = comma(type_of(call), before, call);
    if (!call || !n.op)
        return call;
    /* [intro.object]/8: an empty class subobject may share its address
       with another one ([[no_unique_address]], an empty base), whose value
       zeroing its byte would destroy; it has no value to zero */
    if (empty_object(n.type))
        return call;
    /* [dcl.init]/8.2: the object is zero-initialized, then the
       implicit default constructor runs on it */
    if (analysis.holds_data_member_pointer(n.type))
        return fail("a zero-initialized object with a pointer to data member "
                    "in it",
                    n.at);
    cc::AstQualifiedType t = ast_unqualified_type(type_of(object));
    uint32_t zero = make(cc::AstNodeZero, t, 0, 0, 0, 0, 0);
    return comma(type_of(call), assign(t, object, zero), call);
}

/* [ext:gnu_statement_expressions]: the statements, then the last
   expression's prvalue initializing the result object itself
   (initialize), then the locals destroyed */
template <typename Initialize>
uint32_t CLowering::statement_expression_into(const SemanticNode &x,
                                              Initialize initialize)
{
    size_t mark = live.size();
    OwnedArray<uint32_t> items;
    const SemanticNode &body =
        node(x.as<SemanticNode::Kind::StatementExpression>().substatement());
    block_items(body.as<SemanticNode::Kind::Block>().statements_first(),
                body.as<SemanticNode::Kind::Block>().statements_count(), items);
    uint32_t value =
        initialize(x.as<SemanticNode::Kind::StatementExpression>().result());
    if (!value)
        return 0;
    items.append(c_statement(c, cast(value, void_type, cc::AstCastVoid)));
    destroy(mark, items, x.at);
    live.resize(mark);
    return statement_expression(void_type, block(items));
}

/* [dcl.init]/17.6.1: the prvalue n initializes the object in symbol s
   (of C type t) itself: a constructor's call on it, a conditional's
   operand chosen at run time initializing it ([expr.cond]/7), else its
   value stored */
uint32_t CLowering::initialize_into(uint32_t s, QualifiedType object_type,
                                    cc::AstQualifiedType t, SemanticIndex n,
                                    bool through)
{
    const SemanticNode &x = node(n);
    uint32_t object = c_variable(c, s, t);
    if (through)
        object = dereference(c_variable(c, s, pointer_to(t)), t);
    t = ast_unqualified_type(t);
    /* a constructor's call on an object the tree names (new's) */
    if (x.kind == SemanticNode::Kind::Construct &&
        x.as<SemanticNode::Kind::Construct>().object())
        return expression(n);
    QualifiedType element;
    element_destructor(object_type, element);
    if (x.kind == SemanticNode::Kind::Construct &&
        !x.as<SemanticNode::Kind::Construct>().object()) {
        uint64_t count = element_count(object_type, element);
        if (!count)
            return construct_at(x, object, 0, x.at);
        /* [dcl.init]/7.2: each element, first to last */
        uint32_t loop = each_element(s, t, type(element, x.at), count, false,
                                     x.entity_b(), x.at, x, element);
        if (!loop)
            return 0;
        return statement_expression(void_type, block(&loop, 1));
    }
    /* [expr.comma]/1: the right operand initializes the object */
    if (x.kind == SemanticNode::Kind::Comma && !is_glvalue(x) &&
        built_in_place(object_type)) {
        uint32_t a = discard_written(x.as<SemanticNode::Kind::Comma>().left());
        uint32_t b =
            initialize_into(s, object_type, t,
                            x.as<SemanticNode::Kind::Comma>().right(), through);
        if (!a || !b)
            return 0;
        return comma(void_type, a, cast(b, void_type, cc::AstCastVoid));
    }
    if (x.kind == SemanticNode::Kind::Conditional &&
        x.as<SemanticNode::Kind::Conditional>().when_true() && !is_glvalue(x)) {
        uint32_t cond = truth(
            expression(x.as<SemanticNode::Kind::Conditional>().condition()));
        conditional_depth++;
        uint32_t b = initialize_into(
            s, object_type, t,
            x.as<SemanticNode::Kind::Conditional>().when_true(), through);
        uint32_t c_ = initialize_into(
            s, object_type, t,
            x.as<SemanticNode::Kind::Conditional>().when_false(), through);
        conditional_depth--;
        if (!cond || !b || !c_)
            return 0;
        return make(cc::AstNodeConditional, void_type, cond,
                    cast(b, void_type, cc::AstCastVoid),
                    cast(c_, void_type, cc::AstCastVoid), 0, 0);
    }
    if (x.kind == SemanticNode::Kind::StatementExpression &&
        x.as<SemanticNode::Kind::StatementExpression>().result() &&
        built_in_place(object_type))
        return statement_expression_into(x, [&](SemanticIndex value) {
            return initialize_into(s, object_type, t, value, through);
        });
    if (x.kind == SemanticNode::Kind::InitializerList &&
        piecewise_initializer(n))
        return initialize_list_into(object, object_type, t, n);
    uint32_t value = 0;
    if (x.kind == SemanticNode::Kind::InitializerList)
        /* a braced-init-list's object, its value stored */
        value = compound_literal(n);
    else if (zeroed_in_place(x, object_type))
        return zero_in_place(x, object_type, object, t);
    else if (x.kind == SemanticNode::Kind::Zero &&
             record(object_type).kind != Type::Kind::PointerToMember &&
             analysis.holds_data_member_pointer(object_type))
        return zero_in_place_nulling(x, object_type, object, t);
    else if (x.kind == SemanticNode::Kind::Zero)
        value = scalar_zero(x.type, t, x.at);
    else
        value = initializer(n);
    if (!value)
        return 0;
    return store(t, object_type, object, value);
}

bool CLowering::zeroed_in_place(const SemanticNode &x,
                                QualifiedType object_type)
{
    return x.kind == SemanticNode::Kind::Zero &&
           (record(object_type).kind == Type::Kind::ClassType ||
            record(object_type).kind == Type::Kind::Array) &&
           !analysis.holds_data_member_pointer(object_type);
}

/* the object itself zeroed (memset), never a temporary as large as it
   (Stockfish's FeatureTransformer, 100 MB) */
uint32_t CLowering::zero_in_place(const SemanticNode &x,
                                  QualifiedType object_type, uint32_t object,
                                  cc::AstQualifiedType t)
{
    /* [intro.object]/8: an empty class's byte may be another object's (a
       DenseSetPair's key behind its empty base); zeroing it stores nothing */
    if (empty_object(object_type))
        return cast(object, void_type, cc::AstCastVoid);
    cc::AstQualifiedType v = pointer_to(void_type);
    cc::AstQualifiedType size_type =
        cc::ast_builder_type_basic(cc::AstTypeUnsignedLong);
    std::array<cc::AstQualifiedType, 3> parameters = {
        v, cc::ast_builder_type_basic(cc::AstTypeInt), size_type};
    uint64_t size = 0;
    if (record(object_type).kind == Type::Kind::ClassType)
        size = analysis.entity_table[record(object_type).entity].details().size;
    else
        size = cc::ast_builder_type_size(c, type(object_type, x.at));
    std::array<uint32_t, 3> arguments = {
        address_of(object, pointer_to(t)),
        cc::ast_builder_integer(c, parameters[1], 0),
        cc::ast_builder_integer(c, size_type, static_cast<int64_t>(size))};
    uint32_t call = runtime_call(memset_function, "memset", v,
                                 {parameters.data(), 3}, {arguments.data(), 3});
    if (!call)
        return 0;
    return cast(call, void_type, cc::AstCastVoid);
}

/* [dcl.init.aggr]/9, [except.ctor]/3: "If the initialization of an element ... exits via an exception,
   the elements already initialized are destroyed": the guard of the element the glvalue names, a class
   object with a destructor, declared before the full-expression (one inside the expression's
   statements would end with its block) and set in stmts after the element's
   initialization; the caller clears the guards once the whole aggregate is initialized
   ([dcl.init.list]/5 for the array behind an initializer_list) */
void CLowering::guard_element(uint32_t lvalue, QualifiedType element,
                              TokenIndex at, OwnedArray<uint32_t> &stmts,
                              OwnedArray<uint32_t> &aggregate_guards)
{
    QualifiedType object;
    EntityIndex destructor = element_destructor(element, object);
    if (!destructor)
        return;
    uint32_t guard = guard_temporary(element, destructor, at);
    if (!guard)
        return;
    cc::AstQualifiedType vp = pointer_to(void_type), t = type(element, at);
    stmts.append(c_statement(c, assign(vp, c_variable(c, guard, vp),
                                       cast(address_of(lvalue, pointer_to(t)),
                                            vp, cc::AstCastPointerToPointer))));
    aggregate_guards.append(guard);
}

bool CLowering::piecewise_initializer(SemanticIndex n) const
{
    const SemanticNode &x = node(n);
    if (x.kind == SemanticNode::Kind::Construct ||
        x.kind == SemanticNode::Kind::DefaultMemberInitializer)
        return true;
    /* [dcl.init]/17.6.1, [class.copy.elision]/1: a call's (or a
       conditional's) prvalue of a class that must be built where it is
       initializes the element itself */
    if (x.kind != SemanticNode::Kind::InitializerList &&
        x.kind != SemanticNode::Kind::Zero && !is_glvalue(x) &&
        built_in_place(x.type))
        return true;
    /* [intro.object]/8: an empty class element's byte may be another
       member's ([[no_unique_address]]); a compound literal would store a
       byte over it, store() copies nothing */
    if (x.kind != SemanticNode::Kind::InitializerList &&
        x.kind != SemanticNode::Kind::Zero && empty_object(x.type))
        return true;
    if (x.kind == SemanticNode::Kind::InitializerList) {
        NodeList items = analysis.semantics.nodes(
            x.as<SemanticNode::Kind::InitializerList>().elements_first());
        for (uint32_t i = 0;
             i < x.as<SemanticNode::Kind::InitializerList>().elements_count();
             i++)
            if (piecewise_initializer(items[i]))
                return true;
    }
    return false;
}

uint32_t CLowering::initialize_list_into(uint32_t object,
                                         QualifiedType object_type,
                                         cc::AstQualifiedType t,
                                         SemanticIndex n)
{
    const SemanticNode &x = node(n);
    if (x.kind == SemanticNode::Kind::Construct &&
        !x.as<SemanticNode::Kind::Construct>().object())
        return construct_at(x, object, 0, x.at);
    /* [dcl.init.aggr]/5.1: an element from its default member initializer
       is initialized by it as by an initializer of its own: in place */
    if (x.kind == SemanticNode::Kind::DefaultMemberInitializer &&
        piecewise_initializer(
            x.as<SemanticNode::Kind::DefaultMemberInitializer>()
                .initializer())) {
        uint32_t bound = aggregate_this(x);
        if (!bound)
            return 0;
        uint32_t inner = initialize_list_into(
            object, object_type, t,
            x.as<SemanticNode::Kind::DefaultMemberInitializer>().initializer());
        if (!inner)
            return 0;
        return comma(void_type, bound, cast(inner, void_type, cc::AstCastVoid));
    }
    if (x.kind == SemanticNode::Kind::Comma && !is_glvalue(x) &&
        built_in_place(object_type)) {
        uint32_t a = discard_written(x.as<SemanticNode::Kind::Comma>().left());
        uint32_t b = initialize_list_into(
            object, object_type, t, x.as<SemanticNode::Kind::Comma>().right());
        if (!a || !b)
            return 0;
        return comma(void_type, a, cast(b, void_type, cc::AstCastVoid));
    }
    if (x.kind == SemanticNode::Kind::StatementExpression &&
        x.as<SemanticNode::Kind::StatementExpression>().result() &&
        built_in_place(object_type))
        return statement_expression_into(x, [&](SemanticIndex value) {
            return initialize_list_into(object, object_type, t, value);
        });
    /* [expr.cond]/7: the operand chosen initializes the element */
    if (x.kind == SemanticNode::Kind::Conditional &&
        x.as<SemanticNode::Kind::Conditional>().when_true() && !is_glvalue(x) &&
        built_in_place(object_type)) {
        uint32_t cond = truth(
            expression(x.as<SemanticNode::Kind::Conditional>().condition()));
        conditional_depth++;
        uint32_t b = initialize_list_into(
            object, object_type, t,
            x.as<SemanticNode::Kind::Conditional>().when_true());
        uint32_t c_ = initialize_list_into(
            object, object_type, t,
            x.as<SemanticNode::Kind::Conditional>().when_false());
        conditional_depth--;
        if (!cond || !b || !c_)
            return 0;
        return make(cc::AstNodeConditional, void_type, cond,
                    cast(b, void_type, cc::AstCastVoid),
                    cast(c_, void_type, cc::AstCastVoid), 0, 0);
    }
    if (x.kind == SemanticNode::Kind::InitializerList) {
        NodeList items = analysis.semantics.nodes(
            x.as<SemanticNode::Kind::InitializerList>().elements_first());
        OwnedArray<uint32_t> stmts;
        OwnedArray<uint32_t> aggregate_guards;
        if (record(object_type).kind == Type::Kind::ClassType) {
            EntityIndex ce = record(object_type).entity;
            const Entity &k = analysis.entity_table[ce];
            class_type(ce, x.at);
            /* the member of a union a designator named (x.a), alone
               ([dcl.init.aggr]/3.1); else from the first */
            uint32_t first = 0;
            while (k.union_ &&
                   x.as<SemanticNode::Kind::InitializerList>().union_member() &&
                   first < k.member_count &&
                   analysis.class_members[k.first_member + first] !=
                       x.entity_a())
                first++;
            uint32_t saved_agg_obj = aggregate_object;
            cc::AstQualifiedType saved_agg_type = aggregate_type;
            aggregate_object = object;
            aggregate_type = t;
            for (uint32_t i = first, item = 0;
                 item <
                 x.as<SemanticNode::Kind::InitializerList>().elements_count();
                 i++) {
                if (i >= k.member_count) {
                    aggregate_object = saved_agg_obj;
                    aggregate_type = saved_agg_type;
                    return fail("an initializer for no member", x.at);
                }
                EntityIndex member = analysis.class_members[k.first_member + i];
                const Entity &m = analysis.entity_table[member];
                if (m.bit_field && !m.name)
                    continue;
                cc::AstQualifiedType mt = type(m.type, x.at);
                uint32_t field =
                    cc::ast_builder_member(c, object, c_fields[member], mt);
                uint32_t one =
                    initialize_list_into(field, m.type, mt, items[item++]);
                if (!one) {
                    aggregate_object = saved_agg_obj;
                    aggregate_type = saved_agg_type;
                    return 0;
                }
                stmts.append(c_statement(c, one));
                guard_element(
                    cc::ast_builder_member(c, object, c_fields[member], mt),
                    m.type, x.at, stmts, aggregate_guards);
            }
            aggregate_object = saved_agg_obj;
            aggregate_type = saved_agg_type;
            for (uint32_t g : aggregate_guards)
                stmts.append(c_statement(c, guard_clear(g)));
            return statement_expression(void_type, block(stmts));
        }
        if (record(object_type).kind == Type::Kind::Array) {
            QualifiedType et = record(object_type).operand;
            cc::AstQualifiedType elem_t = type(et, x.at);
            cc::AstQualifiedType ptr_t = pointer_to(elem_t);
            cc::AstQualifiedType idx_t =
                cc::ast_builder_type_basic(cc::AstTypeLong);
            for (uint32_t i = 0;
                 i <
                 x.as<SemanticNode::Kind::InitializerList>().elements_count();
                 i++) {
                uint32_t base = cast(address_of(object, pointer_to(t)), ptr_t,
                                     cc::AstCastPointerToPointer);
                uint32_t idx =
                    cc::ast_builder_integer(c, idx_t, static_cast<int64_t>(i));
                uint32_t elem = make(cc::AstNodeIndex, elem_t, base, idx, 0, 0,
                                     cc::AstNodeFlagLvalue);
                uint32_t one = initialize_list_into(elem, et, elem_t, items[i]);
                if (!one)
                    return 0;
                stmts.append(c_statement(c, one));
                uint32_t again = make(cc::AstNodeIndex, elem_t, base, idx, 0, 0,
                                      cc::AstNodeFlagLvalue);
                guard_element(again, et, x.at, stmts, aggregate_guards);
            }
            for (uint32_t g : aggregate_guards)
                stmts.append(c_statement(c, guard_clear(g)));
            return statement_expression(void_type, block(stmts));
        }
    }
    uint32_t value = 0;
    if (x.kind == SemanticNode::Kind::InitializerList)
        value = compound_literal(n);
    else if (zeroed_in_place(x, object_type))
        return zero_in_place(x, object_type, object, ast_unqualified_type(t));
    else if (x.kind == SemanticNode::Kind::Zero &&
             record(object_type).kind != Type::Kind::PointerToMember &&
             analysis.holds_data_member_pointer(object_type))
        return zero_in_place_nulling(x, object_type, object,
                                     ast_unqualified_type(t));
    else if (x.kind == SemanticNode::Kind::Zero &&
             record(x.type).kind != Type::Kind::ClassType)
        value = scalar_zero(x.type, t, x.at);
    else
        value = initializer(n);
    if (!value)
        return 0;
    return store(ast_unqualified_type(t), object_type, object, value);
}

/* [dcl.init]/6: "To zero-initialize an object ... of scalar type T means
   the object is initialized to the value obtained by converting the
   integer literal 0 to T" */
uint32_t CLowering::scalar_zero(QualifiedType object, cc::AstQualifiedType u,
                                TokenIndex at)
{
    const struct Type &r = record(object);
    uint32_t zero = cc::ast_builder_integer(
        c, cc::ast_builder_type_basic(cc::AstTypeInt), 0);
    if (r.kind == Type::Kind::Pointer)
        return cast(zero, u, cc::AstCastNullPointer);
    if (r.kind == Type::Kind::PointerToMember)
        return null_member_pointer(object, at);
    if (r.kind == Type::Kind::Fundamental &&
        fundamental_type_is_floating(r.fundamental))
        return cast(zero, u, cc::AstCastIntegerToFloat);
    return cast(zero, u, cc::AstCastInteger);
}

/* [basic.lval]/7: a class prvalue where a glvalue is wanted, materialized
   in a temporary of the full-expression ([class.temporary]/2) */
uint32_t CLowering::temporary_object(SemanticIndex n)
{
    const SemanticNode &x = node(n);
    if (!collecting)
        return fail("a class temporary outside a statement", x.at);
    if (static_glvalue)
        return fail("a temporary extended through a member at static storage",
                    x.at);
    cc::AstQualifiedType t = type(x.type, x.at);
    uint32_t held = full_expression_temporary(t);
    EntityIndex destructor =
        analysis.entity_table[record(x.type).entity].details().destructor;
    uint32_t flag = 0, guard = 0;
    if (destructor) {
        flag = constructed_flag();
        guard = guard_temporary(x.type, destructor, x.at);
    }
    uint32_t made = mark_constructed(initialize_into(held, x.type, t, n), flag);
    if (!made)
        return 0;
    if (guard)
        made = comma(void_type, made, guard_set(guard, held, t));
    if (destructor)
        destroyed_temporary(x, held, x.at, flag, guard);
    cc::AstQualifiedType pointer = pointer_to(t);
    uint32_t variable = c_variable(c, held, t);
    return dereference(comma(pointer, made, address_of(variable, pointer)), t);
}

Optional<const SemanticNode &>
CLowering::backing_array(SemanticIndex init) const
{
    const SemanticNode &x = node(init);
    if (x.kind != SemanticNode::Kind::InitializerList ||
        x.as<SemanticNode::Kind::InitializerList>().elements_count() != 2 ||
        record(x.type).kind != Type::Kind::ClassType)
        return none_value;
    /* (the initializer_list's pointer: its conversion is marked as a read
       of the array's compound literal) */
    const SemanticNode &first = node(analysis.semantics.nodes(
        x.as<SemanticNode::Kind::InitializerList>().elements_first())[0]);
    if (first.kind != SemanticNode::Kind::Conversion ||
        first.conversion() != ConversionKind::LvalueToRvalue ||
        node(first.as<SemanticNode::Kind::Conversion>().operand()).kind !=
            SemanticNode::Kind::CompoundLiteral)
        return none_value;
    return node(node(first.as<SemanticNode::Kind::Conversion>().operand())
                    .as<SemanticNode::Kind::CompoundLiteral>()
                    .initializer());
}

/* the object _ZGR<static_owner>_ of type t
   ([abi:mangling-special-temporaries]), weak where static_owner's copies
   link as one */
uint32_t CLowering::reference_temporary_symbol(cc::AstQualifiedType t,
                                               TokenIndex at)
{
    OwnedBuffer zgr;
    if (!itanium_reference_temporary_name(analysis, tokens.pp, static_owner,
                                          static_temporaries, zgr.get()))
        return fail("an entity whose symbol is not mangled", at);
    static_temporaries++;
    OwnedBuffer written;
    if (target_id == pp::PpDarwin)
        common::buffer_string_append(written.get(), "_");
    common::buffer_append(written.get(), zgr.data(), zgr.size());
    EntityIndex named = enclosing_function(static_owner);
    if (!named)
        named = static_owner;
    int storage = cc::AstStorageNone;
    uint32_t linked = 0;
    symbol_linkage(named, storage, linked);
    uint32_t flags = cc::AstSymbolFlagAddressTaken;
    if (linked & cc::AstSymbolFlagWeak)
        flags |= cc::AstSymbolFlagGlobal | cc::AstSymbolFlagWeak |
                 cc::AstSymbolFlagComdat;
    else
        storage = cc::AstStorageStatic;
    /* [class.temporary]/6: it has the reference's storage duration */
    if (analysis.entity_table[static_owner].c11_thread_local)
        flags |= cc::AstSymbolFlagThread;
    bool weak = flags & cc::AstSymbolFlagWeak;
    uint32_t depth = 1;
    if (weak)
        depth = 0;
    uint32_t s = cc::ast_builder_symbol(c, cc::AstSymbolVariable, zgr.data(),
                                        zgr.size(), t, storage, flags, depth);
    if (weak)
        cc::ast_builder_toplevel(c, s);
    cc::ast_builder_symbol_assembler_name(c, s, written.data(), written.size());
    cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagDefined);
    if (weak)
        /* (a weak definition has a value: zero until initialized) */
        cc::ast_builder_symbol_body(c, s,
                                    make(cc::AstNodeZero, t, 0, 0, 0, 0, 0));
    cc::ast_builder_symbol_keep(c, s);
    return s;
}

/* the backing array n of a static std::initializer_list, an object of
   static storage the dynamic initialization constructs */
uint32_t CLowering::static_array(SemanticIndex n)
{
    const SemanticNode &x = node(n);
    QualifiedType element;
    if (!static_owner)
        return fail("a static initializer_list outside a static object", x.at);
    bool destroyed = element_destructor(x.type, element) != 0;
    /* (written when the program runs: not in read-only data, though its
       elements are const) */
    cc::AstQualifiedType t = ast_unqualified_type(type(x.type, x.at));
    const struct Type &array = record(x.type);
    cc::AstQualifiedType element_type =
        ast_unqualified_type(type(array.operand, x.at));
    t = cc::ast_builder_type_array(c, element_type, array.bound, true);
    uint32_t s = reference_temporary_symbol(t, x.at);
    if (!s)
        return 0;
    Optional<const SemanticNode &> outer = static_backing;
    static_backing = none_value;
    size_t entry = static_storage.size();
    static_storage.append({.owner = static_owner, .temporary = s});
    uint32_t made = initialize_into(s, x.type, t, n);
    static_backing = outer;
    if (!made)
        return 0;
    cc::AstQualifiedType pointer = pointer_to(t);
    if (destroyed) {
        /* [class.temporary]/6: the array lives as the list does; its
           elements are destroyed at exit, as a static array's */
        uint32_t f = generated_function("__cxx_global_array_dtor");
        uint32_t loop = destruction(s, x.type, x.at);
        if (!loop)
            return 0;
        cc::ast_builder_symbol_body(c, f, block(&loop, 1));
        cc::ast_builder_symbol_flags_add(c, f, cc::AstSymbolFlagDefined);
        static_storage[entry].destroyer = f;
        if (!direct_destroy_array(
                f, s, x.type, x.at,
                analysis.entity_table[static_owner].c11_thread_local))
            return 0;
        uint32_t registered = destructor_registration(
            f, cc::ast_builder_type_function(c, void_type),
            cast(cc::ast_builder_integer(
                     c, cc::ast_builder_type_basic(cc::AstTypeLong), 0),
                 pointer_to(void_type), cc::AstCastIntegerToPointer),
            analysis.entity_table[static_owner].c11_thread_local);
        if (!registered)
            return 0;
        made = comma(pointer, made, registered);
    }
    return dereference(
        comma(pointer, made, address_of(c_variable(c, s, t), pointer)), t);
}

uint32_t CLowering::array_temporary(SemanticIndex n)
{
    const SemanticNode &x = node(n);
    cc::AstQualifiedType t = type(x.type, x.at);
    uint32_t held = full_expression_temporary(t);
    uint32_t flag = constructed_flag();
    QualifiedType element;
    EntityIndex destructor = element_destructor(x.type, element);
    uint32_t guard = 0;
    if (destructor)
        guard = guard_temporary(x.type, destructor, x.at);
    uint32_t made = mark_constructed(initialize_into(held, x.type, t, n), flag);
    if (!made)
        return 0;
    if (guard)
        made = comma(void_type, made, guard_set(guard, held, t));
    destroyed_temporary(x, held, x.at, flag, guard);
    cc::AstQualifiedType pointer = pointer_to(t);
    uint32_t variable = c_variable(c, held, t);
    return dereference(comma(pointer, made, address_of(variable, pointer)), t);
}

EntityIndex CLowering::element_destructor(QualifiedType type,
                                          QualifiedType &element) const
{
    return analysis.element_destructor(type, element);
}

uint32_t CLowering::full_expression_temporary(cc::AstQualifiedType t)
{
    uint32_t temporary = cc::ast_builder_symbol(
        c, cc::AstSymbolVariable, "", 0, t, cc::AstStorageAuto,
        cc::AstSymbolFlagAddressTaken, 1);
    temporaries.append(c_declare(c, temporary));
    return temporary;
}

bool CLowering::take_extended(const SemanticNode &n)
{
    if (extended_temporary == n) {
        extended_temporary = none_value;
        return true;
    }
    for (const SemanticNode *m : extended_members)
        if (m == &n)
            return true;
    return false;
}

const SemanticNode &CLowering::bound_temporary(SemanticIndex reference) const
{
    const SemanticNode *root = &node(
        node(reference).as<SemanticNode::Kind::BindReference>().operand());
    bool through_base = false;
    for (;;) {
        /* a member of a class prvalue, or of such a member (an xvalue,
           [expr.ref]/6.2): a subobject of the temporary */
        if (root->kind == SemanticNode::Kind::Member &&
            (!is_glvalue(node(root->children()[0])) ||
             node(root->children()[0]).kind == SemanticNode::Kind::Member)) {
            root = &node(root->children()[0]);
            continue;
        }
        if (root->kind != SemanticNode::Kind::Indirection)
            return *root;
        const SemanticNode &operand = node(root->children()[0]);
        /* [dcl.init.ref]/5.3: a base class subobject of the temporary,
           *(Base *)&temporary, through each base on the way: the temporary
           is what lives on */
        if (operand.kind == SemanticNode::Kind::Conversion &&
            operand.conversion() == ConversionKind::DerivedToBase &&
            node(operand.as<SemanticNode::Kind::Conversion>().operand()).kind ==
                SemanticNode::Kind::Address) {
            root = &node(
                node(operand.as<SemanticNode::Kind::Conversion>().operand())
                    .as<SemanticNode::Kind::Address>()
                    .operand());
            through_base = true;
            continue;
        }
        /* [class.temporary]/6.6: a cast to a reference, *&prvalue
           ([expr.static.cast]/4), designates the prvalue's temporary; a
           cast of such a cast, what the inner one designates */
        if (operand.kind == SemanticNode::Kind::Address &&
            operand.as<SemanticNode::Kind::Address>().operand()) {
            const SemanticNode &designated =
                node(operand.as<SemanticNode::Kind::Address>().operand());
            if (!is_glvalue(designated))
                return designated;
            if (designated.kind == SemanticNode::Kind::Indirection) {
                root = &designated;
                continue;
            }
        }
        /* the temporary a class prvalue is materialized into */
        if (through_base && !is_glvalue(operand) &&
            record(operand.type).kind == Type::Kind::ClassType)
            return operand;
        return *root;
    }
}

/* [class.temporary]/6: a temporary bound to a reference member in an
   aggregate's braced-init-list lives as long as the reference */
void CLowering::extend_members(SemanticIndex list)
{
    const SemanticNode &x = node(list);
    /* (op 1: from parentheses, which extend nothing) */
    if (x.kind != SemanticNode::Kind::InitializerList || x.op)
        return;
    NodeList items = analysis.semantics.nodes(
        x.as<SemanticNode::Kind::InitializerList>().elements_first());
    for (uint32_t i = 0;
         i < x.as<SemanticNode::Kind::InitializerList>().elements_count();
         i++) {
        if (node(items[i]).kind == SemanticNode::Kind::BindReference)
            extended_members.append(&bound_temporary(items[i]));
        else
            extend_members(items[i]);
    }
}

void CLowering::destroyed_temporary(const SemanticNode &n, uint32_t temporary,
                                    TokenIndex at, uint32_t flag,
                                    uint32_t guard)
{
    if (!take_extended(n)) {
        uint32_t destroyed = destruction(temporary, n.type, at);
        if (destroyed && guard) {
            /* the lowering destroys it here: the unwinding cleanup is off */
            std::array<uint32_t, 2> items = {c_statement(c, guard_clear(guard)),
                                             destroyed};
            destroyed = block(items.data(), 2);
        }
        if (destroyed)
            destructions.append(if_constructed(destroyed, flag));
        return;
    }
    /* [class.temporary]/6: "The temporary object to which the reference
       is bound ... persists for the lifetime of the reference" */
    ScopeRecord r;
    r.kind = ScopeRecord::Kind::Object;
    r.symbol = temporary;
    r.object_type = n.type;
    r.flag = flag;
    r.guard = guard;
    r.owner = declaring;
    live.append(r);
}

/* [expr.call]/7: an argument of a class constructed as the parameter: its
   address, or [impl.clang] for one passed as C's struct the bytes of a
   temporary, which the caller does not destroy (the function called
   does: destroyed_by_callee) */
uint32_t CLowering::class_argument(SemanticIndex argument,
                                   QualifiedType parameter, TokenIndex at)
{
    if (passed_indirectly(parameter))
        return indirect_argument(argument, parameter, at);
    /* a placement argument kept for the deallocation function: its saved bits (the allocation
       function takes them over; the deallocation call is in the guard's function) */
    for (size_t i = 0; i < saved_arguments.size(); i++)
        if (saved_arguments[i] == argument) {
            if (saved_guards[i] && !saved_frame_pointer)
                handed_guards.append(saved_guards[i]);
            return saved_argument(i);
        }
    const SemanticNode &x = node(argument);
    cc::AstQualifiedType t = type(x.type, at);
    uint32_t held = full_expression_temporary(t);
    /* [except.ctor]/1: the caller's to destroy until the function is called */
    uint32_t guard = 0;
    if (record(x.type).kind == Type::Kind::ClassType) {
        EntityIndex destructor =
            analysis.entity_table[record(x.type).entity].details().destructor;
        if (destructor)
            guard = guard_temporary(x.type, destructor, at);
    }
    uint32_t made = initialize_into(held, x.type, t, argument);
    if (!made)
        return 0;
    if (guard) {
        made = comma(void_type, made, guard_set(guard, held, t));
        handed_guards.append(guard);
    }
    cc::AstQualifiedType value = ast_unqualified_type(t);
    return comma(value, made, c_variable(c, held, t));
}

/* [expr.call]/7, /8: where an argument from handed_guards[first] on is guarded, the callee and the
   arguments evaluated in order into locals and the guards cleared: what to evaluate before the
   call, which then only reads them (0: nothing guarded) */
uint32_t CLowering::hand_over_arguments(size_t first,
                                        OwnedArray<uint32_t> &arguments,
                                        Optional<uint32_t &> callee)
{
    if (handed_guards.size() == first)
        return 0;
    uint32_t before = 0;
    auto then = [&](uint32_t next) {
        if (before)
            before = comma(type_of(next), before, next);
        else
            before = next;
    };
    auto hold = [&](uint32_t &value) {
        cc::AstQualifiedType t = ast_unqualified_type(type_of(value));
        uint32_t held = c_local(c, t);
        temporaries.append(c_declare(c, held));
        then(assign(t, c_variable(c, held, t), value));
        value = c_variable(c, held, t);
    };
    if (callee && !side_effect_free(*callee))
        hold(*callee);
    for (uint32_t &argument : arguments)
        hold(argument);
    for (size_t i = first; i < handed_guards.size(); i++)
        then(guard_clear(handed_guards[i]));
    handed_guards.resize(first);
    return before;
}

/* [expr.call]/7: "When a function is called, each parameter is
   initialized with its corresponding argument"; [abi:calls]: a class
   passed by address is a temporary the caller constructs, whose address
   is the argument, destroyed at the end of the full-expression
   ([class.temporary]/4; clang's, as Itanium's caller-destroyed rule).
   (construct the temporary, &temporary) */
uint32_t CLowering::indirect_argument(SemanticIndex argument,
                                      QualifiedType parameter, TokenIndex at)
{
    /* a placement argument kept for the deallocation function: its temporary */
    for (size_t i = 0; i < saved_arguments.size(); i++)
        if (saved_arguments[i] == argument)
            return address_of(saved_argument(i),
                              pointer_to(type(parameter, at)));
    uint32_t held = temporary_object(argument);
    if (!held)
        return 0;
    return address_of(held, pointer_to(type(parameter, at)));
}

uint32_t CLowering::full_expression(SemanticIndex e, bool discarded,
                                    OwnedArray<uint32_t> &before,
                                    OwnedArray<uint32_t> &after, bool in_block)
{
    Collection k = collect(in_block);
    uint32_t lowered = 0;
    if (discarded)
        lowered = discard(e);
    else
        lowered = initializer(e);
    collected(k, before, after);
    return lowered;
}

CLowering::Collection CLowering::collect(bool in_block)
{
    Collection k;
    k.outer = collecting;
    k.outer_in_block = temporaries_in_block;
    temporaries_in_block = in_block;
    k.first = temporaries.size();
    k.first_destruction = destructions.size();
    collecting = true;
    return k;
}

void CLowering::collected(const Collection &k, OwnedArray<uint32_t> &before,
                          OwnedArray<uint32_t> &after)
{
    collecting = k.outer;
    temporaries_in_block = k.outer_in_block;
    for (size_t i = k.first; i < temporaries.size(); i++)
        before.append(temporaries[i]);
    /* [class.temporary]/5: destroyed in the reverse order of their
       construction */
    for (size_t i = destructions.size(); i-- > k.first_destruction;)
        after.append(destructions[i]);
    temporaries.resize(k.first);
    destructions.resize(k.first_destruction);
}

/* [intro.execution]/5: a full-expression where C wants an expression (a
   condition, a for statement's step): ({ temporaries; T r = e;
   destructions; r; }), a glvalue's address held instead of its value; the
   temporaries' unwinding guards in that block ([except.ctor]/1) */
uint32_t CLowering::full_value(SemanticIndex e, bool discarded)
{
    OwnedArray<uint32_t> items, after;
    uint32_t value = full_expression(e, discarded, items, after, true);
    if (!value || (items.empty() && after.empty()))
        return value;
    cc::AstQualifiedType t = type_of(value);
    if (discarded || ast_unqualified_type(t) == void_type) {
        items.append(c_statement(c, value));
        for (uint32_t a : after)
            items.append(a);
        return statement_expression(void_type, block(items));
    }
    bool lvalue =
        cc::ast_builder_ast(c)->nodes[value].flags & cc::AstNodeFlagLvalue;
    cc::AstQualifiedType held_type = ast_unqualified_type(t);
    if (lvalue) {
        held_type = pointer_to(t);
        value = address_of(value, held_type);
    }
    uint32_t held = c_local(c, held_type);
    items.append(c_declare(c, held, value));
    for (uint32_t a : after)
        items.append(a);
    items.append(cc::ast_builder_node(c, cc::AstNodeExpression, held_type,
                                      c_variable(c, held, held_type), 0, 0, 0,
                                      0));
    uint32_t result = statement_expression(held_type, block(items));
    if (!lvalue)
        return result;
    return dereference(result, t);
}

/* [class.temporary]/6: whether the binding n is the initializer root of
   a static variable's, or a reference member's in its braced list: the
   temporary lives as long as the variable */
bool CLowering::extends_to_static_owner(SemanticIndex root,
                                        const SemanticNode &n) const
{
    const SemanticNode &x = node(root);
    if (&x == &n)
        return true;
    if (x.kind != SemanticNode::Kind::InitializerList || x.op)
        return false;
    NodeList items = analysis.semantics.nodes(
        x.as<SemanticNode::Kind::InitializerList>().elements_first());
    for (uint32_t i = 0;
         i < x.as<SemanticNode::Kind::InitializerList>().elements_count(); i++)
        if (extends_to_static_owner(items[i], n))
            return true;
    return false;
}

/* [dcl.init.ref]: the address of the object a reference is bound to; a
   prvalue's is a temporary's ([class.temporary]), the enclosing block's
   object as C's compound literal is */
uint32_t CLowering::bind_reference(const SemanticNode &n)
{
    /* (an Address node too: the object argument of a prvalue) */
    const SemanticIndex bound_operand = n.children()[0];
    cc::AstQualifiedType pointer = type(n.type, n.at);
    const SemanticNode &bound = node(bound_operand);
    if (is_glvalue(bound)) {
        static_glvalue = static_owner && &n == &node(static_root);
        uint32_t a = object(bound_operand);
        static_glvalue = false;
        if (!a)
            return 0;
        return address_of(a, pointer);
    }
    if (!in_function)
        return fail("a temporary bound to a reference of static storage", n.at);
    if (static_owner && extends_to_static_owner(static_root, n))
        return static_temporary(n, pointer);
    EntityIndex cls = record(bound.type).entity;
    if (record(bound.type).kind == Type::Kind::ClassType &&
        (analysis.entity_table[cls].details().destructor ||
         (built_in_place(bound.type) &&
          bound.kind == SemanticNode::Kind::Call))) {
        /* [class.temporary]/4 and /6: a temporary with a destructor,
           destroyed by the full-expression or as the reference dies: the
           object construct() or call() made */
        uint32_t held = object(bound_operand);
        if (!held)
            return 0;
        return address_of(held, pointer);
    }
    if (built_in_place(bound.type) &&
        bound.kind == SemanticNode::Kind::Construct && collecting) {
        /* constructed in its temporary, never copied there */
        uint32_t held = temporary_object(bound_operand);
        if (!held)
            return 0;
        return address_of(held, pointer);
    }
    QualifiedType element;
    if (record(bound.type).kind == Type::Kind::Array &&
        element_destructor(bound.type, element)) {
        /* [class.temporary]/4: an array whose elements have destructors,
           destroyed as one object */
        if (!collecting)
            return fail("an array temporary with destructors outside a "
                        "statement",
                        n.at);
        uint32_t held = array_temporary(bound_operand);
        if (!held)
            return 0;
        return address_of(held, pointer);
    }
    uint32_t literal = compound_literal(bound_operand);
    if (!literal)
        return 0;
    return make(cc::AstNodeAddress, pointer, literal, 0, 0, 0, 0);
}

/* [class.temporary]/6, [basic.stc.static]: the prvalue a namespace-scope
   reference is initialized by, held in an object of static storage
   _ZGR<the variable's name>_ ([abi:mangling-special-temporaries]) constructed by the initialization, its
   destructor registered with __cxa_atexit */
uint32_t CLowering::static_temporary(const SemanticNode &n,
                                     cc::AstQualifiedType pointer)
{
    const SemanticNode &bound =
        node(n.as<SemanticNode::Kind::BindReference>().operand());
    QualifiedType element;
    if (record(bound.type).kind == Type::Kind::Array &&
        element_destructor(bound.type, element))
        return fail("a static reference to an array temporary with "
                    "destructors",
                    n.at);
    cc::AstQualifiedType t = type(bound.type, bound.at);
    uint32_t s = reference_temporary_symbol(t, n.at);
    if (!s)
        return 0;
    static_storage.append({.owner = static_owner, .temporary = s});
    uint32_t made = initialize_into(
        s, bound.type, t, n.as<SemanticNode::Kind::BindReference>().operand());
    if (!made)
        return 0;
    uint32_t address = address_of(c_variable(c, s, t), pointer);
    if (record(bound.type).kind == Type::Kind::ClassType) {
        EntityIndex destructor =
            analysis.entity_table[record(bound.type).entity]
                .details()
                .destructor;
        if (destructor) {
            uint32_t registered = destructor_registration(
                special_callee(destructor, n.at), entity_type(destructor, n.at),
                address_of(c_variable(c, s, t), pointer_to(t)),
                analysis.entity_table[static_owner].c11_thread_local);
            if (!registered)
                return 0;
            made = comma(pointer, made, registered);
        }
    }
    return comma(pointer, made, address);
}

/* ... the temporary of a member access bound (LitType{}.value): the whole
   as data, the reference's value the member's address */
uint32_t CLowering::extended_member_data(EntityIndex e, SemanticIndex binding,
                                         SemanticIndex whole)
{
    const SemanticNode &n = node(binding);
    const SemanticNode &bound = node(whole);
    cc::AstQualifiedType t =
        type(QualifiedType::make(bound.type.unqualified(), cv_none), n.at);
    static_owner = e;
    static_root = binding;
    static_temporaries = 0;
    uint32_t s = reference_temporary_symbol(t, n.at);
    uint32_t value = 0;
    if (s)
        value = expression(whole);
    static_owner = {};
    static_root = {};
    if (!value)
        return 0;
    cc::ast_builder_symbol_body(c, s, value);
    /* the member accesses from the whole outward */
    OwnedArray<SemanticIndex> accesses;
    for (SemanticIndex p = n.children()[0]; p != whole;
         p = node(p).children()[0])
        accesses.append(p);
    uint32_t object = c_variable(c, s, t);
    for (size_t i = accesses.size(); i-- > 0;) {
        object = member_access(node(accesses[i]), object);
        if (!object)
            return 0;
    }
    return address_of(object, type(n.type, n.at));
}

uint32_t CLowering::extended_temporary_data(EntityIndex e,
                                            SemanticIndex binding)
{
    const SemanticNode &n = node(binding);
    if (SemanticIndex whole = constants.temporary_of_member(
            n.as<SemanticNode::Kind::BindReference>().operand()))
        return extended_member_data(e, binding, whole);
    SemanticIndex prvalue = n.as<SemanticNode::Kind::BindReference>().operand(),
                  materialized = {};
    if (is_glvalue(node(n.as<SemanticNode::Kind::BindReference>().operand())))
        prvalue = constants.cast_temporary(
            n.as<SemanticNode::Kind::BindReference>().operand(), materialized);
    const SemanticNode &bound = node(prvalue);
    /* (the cast's type, of the first reference it was bound to) */
    QualifiedType referred = n.type;
    if (materialized)
        referred = node(materialized).type;
    const struct Type &rt = record(referred);
    if (rt.kind == Type::Kind::LvalueReference ||
        rt.kind == Type::Kind::RvalueReference ||
        rt.kind == Type::Kind::Pointer)
        referred = rt.operand;
    /* [dcl.stc]/8: a mutable subobject may be written through a const
       reference, so such a temporary is writable data */
    Qualifiers cv = referred.cv();
    if (has_mutable_subobject(analysis, bound.type))
        cv = {};
    cc::AstQualifiedType t =
        type(QualifiedType::make(bound.type.unqualified(), cv), n.at);
    for (const ExtendedTemporarySymbol &made : extended_temporaries)
        if (made.reference == e)
            return address_of(c_variable(c, made.symbol, made.type),
                              type(n.type, n.at));
    static_owner = e;
    static_root = binding;
    static_temporaries = 0;
    uint32_t s = reference_temporary_symbol(t, n.at);
    uint32_t value = 0;
    if (s)
        value = expression(prvalue);
    static_owner = {};
    static_root = {};
    if (!value)
        return 0;
    cc::ast_builder_symbol_body(c, s, value);
    extended_temporaries.append({.reference = e, .symbol = s, .type = t});
    return address_of(c_variable(c, s, t), type(n.type, n.at));
}

/* the object a reference of static storage duration names when it extends
   a constant temporary (its _ZGR symbol), or 0 */
uint32_t CLowering::extended_temporary_object(EntityIndex e)
{
    const Entity &x = analysis.entity_table[e];
    if (x.kind != Entity::Kind::Variable || !is_reference(x.type) ||
        x.automatic || x.c11_thread_local || x.nonstatic_member ||
        !x.definition || !constants.constant_extended_temporary(x.definition))
        return 0;
    if (!extended_temporary_data(e, x.definition))
        return 0;
    for (const ExtendedTemporarySymbol &made : extended_temporaries)
        if (made.reference == e)
            return c_variable(c, made.symbol, made.type);
    return 0;
}

/* the prvalue n held in a temporary of the enclosing block, as C's
   compound literal is: an initializer list as an operand */
uint32_t CLowering::compound_literal(SemanticIndex n)
{
    const SemanticNode &held = node(n);
    if (!in_function)
        return fail("a temporary of static storage", held.at);
    if (held.kind == SemanticNode::Kind::InitializerList &&
        piecewise_initializer(n)) {
        cc::AstQualifiedType t = type(held.type, held.at);
        uint32_t temp = full_expression_temporary(t);
        uint32_t init = initialize_into(temp, held.type, t, n);
        if (!init)
            return 0;
        cc::AstQualifiedType ptr = pointer_to(t);
        return dereference(
            comma(ptr, init, address_of(c_variable(c, temp, t), ptr)), t);
    }
    uint32_t value = expression(n);
    if (!value)
        return 0;
    return compound_literal_of(value, type(held.type, held.at));
}

/* (t){value}: an object of type t initialized by an initializer node */
uint32_t CLowering::compound_literal_of(uint32_t value, cc::AstQualifiedType t)
{
    uint32_t temporary = cc::ast_builder_symbol(
        c, cc::AstSymbolVariable, "", 0, t, cc::AstStorageAuto,
        cc::AstSymbolFlagAddressTaken, 1);
    cc::ast_builder_symbol_body(c, temporary, value);
    return make(cc::AstNodeCompoundLiteral, t, value, temporary, 0, 0,
                cc::AstNodeFlagLvalue);
}

/* [dcl.init.aggr]: an array's elements in order, the rest zero */
uint32_t CLowering::initializer_list(const SemanticNode &n)
{
    auto initializer_list_node = n.as<SemanticNode::Kind::InitializerList>();
    if (record(n.type).kind == Type::Kind::ClassType) {
        /* a struct's initializer: a value per field, in order; none (0)
           for an unnamed bit-field, which is no element ([class.bit]/2) */
        OwnedArray<uint32_t> values;
        NodeList items =
            analysis.semantics.nodes(initializer_list_node.elements_first());
        EntityIndex ce = record(n.type).entity;
        const Entity &x = analysis.entity_table[ce];
        class_type(ce, n.at);
        EntityIndex complete = vptr_class;
        uint64_t at = vptr_offset;
        bool data_only = data_initialized == ce;
        data_initialized = {};
        vptr_class = {};
        vptr_offset = 0;
        if (!complete) {
            complete = ce;
            at = 0;
        }
        if (x.union_ &&
            n.as<SemanticNode::Kind::InitializerList>().union_member()) {
            /* a union's member a designator named but the first (n.a): C's
               field a, the list holding its value alone after zeros */
            uint32_t union_field = c_fields[n.entity_a()];
            for (uint32_t i = 0; i < union_field; i++)
                values.append(0);
            uint32_t e = expression(items[0]);
            if (!e)
                return 0;
            values.append(e);
            return make(cc::AstNodeInitializer, type(n.type, n.at), union_field,
                        cc::ast_builder_list(c, values.data(), values.size()),
                        values.size(), 2, 0);
        }
        for (uint32_t i = 0, item = 0;
             item < initializer_list_node.elements_count(); i++) {
            if (i >= x.member_count)
                return fail("an initializer for no member", n.at);
            EntityIndex member = analysis.class_members[x.first_member + i];
            /* the padding fields before it (class_type); a primary base's
               field is first, whatever its place among the bases */
            while (values.size() <= c_fields[member])
                values.append(0);
            if (!analysis.initializer_member(member))
                continue;
            const Entity &m = analysis.entity_table[member];
            EntityIndex data_of = {};
            if (tail_reused[member]) {
                /* its value is an initializer of the struct the field
                   has, which only a list can be retyped to */
                data_of = record(m.type).entity;
                if (analysis.entity_table[data_of]
                        .details()
                        .virtual_base_count ||
                    node(items[item]).kind !=
                        SemanticNode::Kind::InitializerList)
                    return fail("an initializer of a base whose tail padding "
                                "is reused",
                                n.at);
            }
            if (m.base_subobject) {
                vptr_class = complete;
                vptr_offset = at + m.details().offset;
            }
            data_initialized = data_of;
            uint32_t e = expression(items[item++]);
            data_initialized = {};
            vptr_class = {};
            vptr_offset = 0;
            if (!e)
                return 0;
            values[c_fields[member]] = e;
        }
        /* [basic.start.static]/2, [abi:class-types]: a constant dynamic
           object's virtual table pointer is part of its value, no
           constructor storing it: the address point, in the complete
           object's table, of the group at this subobject */
        Optional<const DynamicClass &> dynamic = analysis.dynamic_of(ce);
        if (dynamic && !dynamic->primary_base) {
            if (analysis.entity_table[complete].details().virtual_base_count)
                return fail("a constant object with virtual bases", n.at);
            Optional<const DynamicClass &> whole =
                analysis.dynamic_of(complete);
            uint32_t group = 0;
            while (group < whole->group_count &&
                   analysis.vtable_groups[whole->first_group + group].offset !=
                       at)
                group++;
            if (group == whole->group_count)
                return fail("a constant object's virtual table pointer", n.at);
            uint32_t point = address_point(complete, group, n.at);
            if (!point)
                return 0;
            if (values.empty())
                values.append(0);
            values[0] = cast(point, pointer_to(pointer_to(void_type)),
                             cc::AstCastPointerToPointer);
        }
        /* the members C zero-fills: a pointer to data member's null value
           is not zero bits ([abi:data-member-pointers]) */
        if (analysis.holds_data_member_pointer(n.type)) {
            for (EntityIndex member : analysis.members_of(x)) {
                QualifiedType member_type = analysis.entity_table[member].type;
                if (c_fields[member] < values.size() ||
                    !analysis.holds_data_member_pointer(member_type))
                    continue;
                /* (a pointer, or an array of them, is made here; a class
                   of them stays refused) */
                uint32_t nulls = null_member_array(member_type, n.at);
                if (record(member_type).kind != Type::Kind::PointerToMember &&
                    !nulls)
                    return fail("a pointer to data member zero-initialized "
                                "as part of an object",
                                n.at);
                while (values.size() <= c_fields[member])
                    values.append(0);
                if (nulls)
                    values[c_fields[member]] = nulls;
                else
                    values[c_fields[member]] =
                        null_member_pointer(member_type, n.at);
            }
        }
        auto value_count = values.size();
        /* a union's: the value of field a (C's aux 2), the first */
        uint16_t aux = 0;
        if (analysis.entity_table[record(n.type).entity].union_)
            aux = 2;
        cc::AstQualifiedType made = type(n.type, n.at);
        if (data_only)
            made = data_type(ce, n.at);
        return make(cc::AstNodeInitializer, made, 0,
                    cc::ast_builder_list(c, values.data(), value_count),
                    value_count, aux, 0);
    }
    OwnedArray<uint32_t> runs;
    NodeList items =
        analysis.semantics.nodes(initializer_list_node.elements_first());
    if (analysis.holds_data_member_pointer(n.type) &&
        (!record(n.type).bound_known ||
         initializer_list_node.elements_count() < record(n.type).bound))
        return fail("a pointer to data member zero-initialized as part of "
                    "an object",
                    n.at);
    for (uint32_t i = 0; i < initializer_list_node.elements_count(); i++) {
        uint32_t e = expression(items[i]);
        if (!e)
            return 0;
        runs.append(i);
        runs.append(i);
        runs.append(e);
    }
    return make(cc::AstNodeInitializer, type(n.type, n.at), 0,
                cc::ast_builder_list(c, runs.data(), runs.size()),
                initializer_list_node.elements_count(), 1, 0);
}

} // namespace cplusplus::lowering
