/* expression.cpp: expressions: each kind of semantic node as C (lower-internal.h) */
#include <array>
#include "lower-internal.h"

namespace cplusplus::lowering
{

/* [expr.const]/13: whether call n names an immediate function */
bool CLowering::calls_immediate_function(const SemanticNode &n) const
{
    uint32_t callee = n.a;
    while (callee && node(callee).kind == SemanticNode::Kind::Conversion)
        callee = node(callee).a;
    return callee && node(callee).kind == SemanticNode::Kind::Entity &&
           analysis.entity_table[node(callee).entity_a()].immediate;
}
uint32_t CLowering::expression(uint32_t index)
{
    if (failure.what)
        return 0;
    for (size_t i = 0; i < saved_arguments.size(); i++)
        if (saved_arguments[i] == index)
            return saved_argument(i);
    at_result_object = index == result_object;
    if (at_result_object)
        result_object = 0;
    const SemanticNode &n = node(index);
    switch (n.kind) {
    case SemanticNode::Kind::Constant:
        return constant(n);
    case SemanticNode::Kind::StringLiteral:
        return string_literal(n);
    case SemanticNode::Kind::SourceLocation:
        return SourceLocation(n);
    case SemanticNode::Kind::PredefinedName:
        return predefined_name(n);
    case SemanticNode::Kind::DefaultArgument:
        return default_argument(n);
    case SemanticNode::Kind::StatementExpression: {
        /* a class that must be built where it is, with no result object
           given: a temporary ([class.temporary]/2) */
        if (n.b && !at_result_object && collecting &&
            record(n.type).kind == Type::Kind::ClassType &&
            built_in_place(n.type))
            return temporary_object(index);
        size_t mark = live.size();
        OwnedArray<uint32_t> items;
        const SemanticNode &blk = node(n.a);
        block_items(blk.first, blk.count, items);
        const struct Type &rt = record(n.type);
        bool is_void = rt.kind == Type::Kind::Fundamental &&
                       rt.fundamental == FundamentalType::Void;
        if (n.b && !is_void) {
            cc::AstQualifiedType t = type(n.type, n.at);
            uint32_t val = expression(n.b);
            if (!val)
                return 0;
            if (live.size() > mark) {
                uint32_t tmp = c_local(c, t);
                items.append(c_declare(c, tmp));
                items.append(
                    c_statement(c, assign(t, c_variable(c, tmp, t), val)));
                destroy(mark, items, n.at);
                live.resize(mark);
                items.append(cc::ast_builder_node(c, cc::AstNodeExpression, t,
                                                  c_variable(c, tmp, t), 0, 0,
                                                  0, 0));
            } else {
                items.append(cc::ast_builder_node(c, cc::AstNodeExpression, t,
                                                  val, 0, 0, 0, 0));
            }
            return statement_expression(t, block(items));
        }
        if (n.b) {
            uint32_t val = discard(n.b);
            if (val)
                items.append(c_statement(c, val));
        }
        destroy(mark, items, n.at);
        live.resize(mark);
        return statement_expression(void_type, block(items));
    }
    case SemanticNode::Kind::Entity: {
        EntityIndex e = n.entity_a();
        const Entity &x = analysis.entity_table[e];
        /* [basic.def.odr]/4: a reference usable in constant expressions
           is not odr-used: its name is the object its initializer binds,
           of static storage duration (clang emits no definition) */
        if (uint32_t referent = constant_reference_referent(e))
            return object(referent);
        /* ... or, in a static initializer, a constant temporary it
           extends: its _ZGR object (&r an address constant,
           [expr.const]/13; code reads the reference, as clang) */
        if (!in_function)
            if (uint32_t extended = extended_temporary_object(e))
                return extended;
        uint32_t s = symbol(e, n.at);
        if (!s)
            return 0;
        cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagUsed);
        if (x.kind == Entity::Kind::Function)
            return make(cc::AstNodeVariable, type(x.type, n.at), s, 0, 0, 0, 0);
        if (e == named_return && named_return)
            return result_node(type(x.type, n.at));
        if (indirect_parameter(e))
            /* the object at the address the caller passed */
            return dereference(c_variable(c, s, parameter_type(x.type, n.at)),
                               type(x.type, n.at));
        cc::AstQualifiedType t = type(x.type, n.at);
        uint32_t var = 0;
        if (needs_thread_wrapper(e)) {
            uint32_t address = thread_wrapper(e, n.at);
            if (!address)
                return 0;
            if (is_reference(x.type))
                var = address;
            else
                var = dereference(address, t);
        } else {
            var = c_variable(c, s, t);
        }
        if (!is_reference(x.type))
            return var;
        /* [dcl.ref]: a name of a reference is the object it refers to */
        uint8_t flags = cc::AstNodeFlagLvalue;
        if (record(n.type).kind == Type::Kind::Function)
            flags = 0;
        return make(cc::AstNodeDereference, type(n.type, n.at), var, 0, 0, 0,
                    flags);
    }
    case SemanticNode::Kind::Conversion: {
        uint32_t value = conversion(n);
        /* [ext:clang_vla] a cast to a variably modified type evaluates the
           bounds its type-id writes (as C's, [expr.cast]) */
        if (value && analysis.has_variable_bound(n.type) &&
            !analysis.has_variable_bound(node(n.a).type))
            return cc::ast_builder_vla_bounds_evaluated(c, type(n.type, n.at),
                                                        value);
        return value;
    }
    case SemanticNode::Kind::Unary: {
        uint32_t a = expression(n.a);
        if (!a)
            return 0;
        int op = c_operator(static_cast<PreprocessingOpOrPunc>(n.op));
        if (op == lex::LexTokenExclamation)
            return to_bool(make(cc::AstNodeUnary,
                                cc::ast_builder_type_basic(cc::AstTypeInt),
                                truth(a), 0, 0, lex::LexTokenExclamation, 0));
        if (!op)
            return fail("a unary operator", n.at);
        return make(cc::AstNodeUnary, ast_unqualified_type(type(n.type, n.at)),
                    a, 0, 0, static_cast<uint16_t>(op), 0);
    }
    case SemanticNode::Kind::Address: {
        if (!is_glvalue(node(n.a)))
            /* the implicit object argument of a prvalue: [basic.lval]/7
               the temporary it is materialized into */
            return bind_reference(n);
        uint32_t a = object(n.a);
        if (!a)
            return 0;
        return address_of(a, type(n.type, n.at));
    }
    case SemanticNode::Kind::Indirection: {
        uint32_t a = expression(n.a);
        if (!a)
            return 0;
        uint8_t flags = cc::AstNodeFlagLvalue;
        if (record(n.type).kind == Type::Kind::Function)
            flags = 0;
        return make(cc::AstNodeDereference, type(n.type, n.at), a, 0, 0, 0,
                    flags);
    }
    case SemanticNode::Kind::Increment: {
        uint32_t a = object(n.a);
        if (!a)
            return 0;
        int op = cc::AstNodePreIncrement;
        switch (static_cast<IncrementKind>(n.op)) {
        case IncrementKind::PreIncrement:
            op = cc::AstNodePreIncrement;
            break;
        case IncrementKind::PreDecrement:
            op = cc::AstNodePreDecrement;
            break;
        case IncrementKind::PostIncrement:
            op = cc::AstNodePostIncrement;
            break;
        case IncrementKind::PostDecrement:
            op = cc::AstNodePostDecrement;
            break;
        }
        return make(op, ast_unqualified_type(type_of(a)), a, 0, 0, 0, 0);
    }
    case SemanticNode::Kind::Binary:
        return binary(n);
    case SemanticNode::Kind::LogicalAnd:
    case SemanticNode::Kind::LogicalOr: {
        uint32_t a = expression(n.a);
        conditional_depth++;
        uint32_t b = expression(n.b);
        conditional_depth--;
        if (!a || !b)
            return 0;
        int op = cc::AstNodeLogicalAnd;
        if (n.kind == SemanticNode::Kind::LogicalOr)
            op = cc::AstNodeLogicalOr;
        return to_bool(make(op, cc::ast_builder_type_basic(cc::AstTypeInt),
                            truth(a), truth(b), 0, 0, 0));
    }
    case SemanticNode::Kind::Assignment:
        return assignment(n);
    case SemanticNode::Kind::Conditional: {
        conditional_depth++;
        uint32_t lowered = conditional(n);
        conditional_depth--;
        return lowered;
    }
    case SemanticNode::Kind::Comma: {
        cc::AstQualifiedType t = type(n.type, n.at);
        /* [expr.comma]/1, [class.copy.elision]/1: a prvalue's result object
           is the right operand's: it is no temporary of its own */
        bool initializes = at_result_object;
        uint32_t a = discard_written(n.a);
        if (!is_glvalue(n)) {
            if (initializes)
                result_object = n.b;
            return comma(ast_unqualified_type(t), a, expression(n.b));
        }
        cc::AstQualifiedType pointer = pointer_to(t);
        uint32_t b = object(n.b);
        if (!b)
            return 0;
        uint32_t selected = comma(pointer, a, address_of(b, pointer));
        return dereference(selected, t);
    }
    case SemanticNode::Kind::Call:
        /* [expr.const]/13: an immediate invocation is its value (one of
           type void has none: nothing is left of it) */
        if (n.evaluation == Constness::Constant &&
            record(n.type).kind == Type::Kind::Fundamental &&
            record(n.type).fundamental == FundamentalType::Void)
            return cast(cc::ast_builder_integer(
                            c, cc::ast_builder_type_basic(cc::AstTypeInt), 0),
                        void_type, cc::AstCastVoid);
        if (n.evaluation == Constness::Constant)
            return constant(n);
        if (calls_immediate_function(n))
            return fail("an immediate invocation whose value is not kept "
                        "as data",
                        n.at);
        /* a class result returned by address that initializes no object:
           materialized ([class.temporary]/2) */
        if (!at_result_object && !is_glvalue(n) && built_in_place(n.type))
            return temporary_object(index);
        return call(n);
    case SemanticNode::Kind::Subscript: {
        if (is_vector_kind(record(node(n.a).type).kind))
            return vector_lane(n);
        uint32_t a = expression(n.a), b = expression(n.b);
        if (!a || !b)
            return 0;
        return make(cc::AstNodeIndex, type(n.type, n.at), a, to_ptrdiff(b), 0,
                    0, cc::AstNodeFlagLvalue);
    }
    case SemanticNode::Kind::Member: {
        /* [expr.ref]/6.2: the member subobject; of a glvalue, the object
           it designates (an assignment's result is one) */
        uint32_t base = 0;
        if (is_glvalue(node(n.a)))
            base = object(n.a);
        else if (node(n.a).kind == SemanticNode::Kind::InitializerList ||
                 node(n.a).kind == SemanticNode::Kind::Zero)
            base = temporary_object(n.a);
        else
            base = expression(n.a);
        if (!base)
            return 0;
        return member_access(n, base);
    }
    case SemanticNode::Kind::MemberPointer:
        return member_pointer(index);
    case SemanticNode::Kind::MemberPointerAccess:
        return member_pointer_object(n);
    case SemanticNode::Kind::Zero:
        if (record(n.type).kind == Type::Kind::PointerToMember)
            return null_member_pointer(n.type, n.at);
        if (analysis.holds_data_member_pointer(n.type))
            return fail("a zero-initialized object with a pointer to data "
                        "member in it",
                        n.at);
        return make(cc::AstNodeZero, type(n.type, n.at), 0, 0, 0, 0, 0);
    case SemanticNode::Kind::InitializerList:
        return initializer_list(n);
    case SemanticNode::Kind::CompoundLiteral: {
        /* [dcl.init.list]/5, [class.temporary]: an initializer_list's
           backing array whose elements have destructors: constructed in
           place and destroyed as one object, not built of temporaries
           copied in as bytes */
        QualifiedType element;
        if (static_backing == &node(n.a))
            return static_array(n.a);
        if (collecting && !static_glvalue &&
            node(n.a).kind == SemanticNode::Kind::InitializerList &&
            record(node(n.a).type).kind == Type::Kind::Array &&
            element_destructor(node(n.a).type, element))
            return array_temporary(n.a);
        return compound_literal(n.a);
    }
    case SemanticNode::Kind::VectorShuffle: {
        if (n.op >= 15) {
            CheckedSpan<const uint32_t> operands =
                analysis.semantics.items(n.first);
            std::array<uint32_t, 3> values = {0, 0, 0};
            for (uint32_t i = 0; i < n.count && i < 3; i++) {
                values[i] = expression(operands[i]);
                if (!values[i])
                    return 0;
            }
            return cc::ast_builder_x86_generic(
                c, SemanticAnalysis::x86_generic_builtin(n.op), values.data(),
                n.count);
        }
        uint32_t a = expression(n.a);
        if (!a)
            return 0;
        if (n.op >= 9)
            return cc::ast_builder_vector_reduce(c, n.op - 9, a);
        if (n.op == 8)
            return cc::ast_builder_vector_abs(c, a);
        uint32_t b = expression(n.b);
        if (!b)
            return 0;
        if (n.op >= 4)
            return cc::ast_builder_vector_saturate(c, n.op == 5, a, b);
        if (n.op)
            return cc::ast_builder_vector_minmax(c, n.op == 3, a, b);
        CheckedSpan<const uint32_t> items = analysis.semantics.items(n.first);
        std::array<int32_t, 64> indices;
        for (uint32_t i = 0; i < n.count && i < 64; i++)
            indices[i] = static_cast<int32_t>(node(items[i]).value);
        return cc::ast_builder_shuffle_vector(
            c, ast_unqualified_type(type(n.type, n.at)), a, b, indices.data(),
            n.count);
    }
    case SemanticNode::Kind::ComplexValue: {
        uint32_t re = expression(n.a);
        uint32_t im = expression(n.b);
        if (!re || !im)
            return 0;
        return cc::ast_builder_complex(
            c, ast_unqualified_type(type(n.type, n.at)), re, im);
    }
    case SemanticNode::Kind::ComplexPart: {
        uint32_t v = expression(n.a);
        if (!v)
            return 0;
        return cc::ast_builder_complex_part(c, v, n.op);
    }
    case SemanticNode::Kind::BindReference:
        return bind_reference(n);
    case SemanticNode::Kind::Construct:
        /* [class.temporary]/4: one with a destructor is destroyed at the
           end of the full-expression */
        if (!n.a && !at_result_object &&
            analysis.entity_table[record(n.type).entity].details().destructor)
            return temporary_object(index);
        return construct(n);
    case SemanticNode::Kind::NewObject:
        return new_object(n);
    case SemanticNode::Kind::ArraySize:
        return array_size(n);
    case SemanticNode::Kind::VariableSize:
        /* [ext:clang_vla] */
        return cc::ast_builder_sizeof_vla(c, type(n.computation, n.at));
    case SemanticNode::Kind::DeleteObject:
        return delete_object(n);
    case SemanticNode::Kind::ThrowException:
        return throw_expression(n);
    case SemanticNode::Kind::ExceptionObject:
        return exception_object(n);
    case SemanticNode::Kind::ArrayCount:
        if (!count_symbol)
            return fail("an array count outside new or delete", n.at);
        return c_variable(c, count_symbol, type(n.type, n.at));
    case SemanticNode::Kind::ArrayIndex:
        if (!array_index_symbol)
            return fail("an array index outside an array loop", n.at);
        return c_variable(c, array_index_symbol,
                          cc::ast_builder_type_basic(cc::AstTypeLong));
    case SemanticNode::Kind::Allocated:
        if (!allocated_symbol)
            return fail("an allocated pointer outside new or delete", n.at);
        return c_variable(c, allocated_symbol, allocated_type);
    case SemanticNode::Kind::VaArg: {
        uint32_t list = expression(n.a);
        if (!list)
            return 0;
        return cc::ast_builder_node(c, cc::AstNodeVaArg,
                                    ast_unqualified_type(type(n.type, n.at)),
                                    list, 0, 0, 0, 0);
    }
    case SemanticNode::Kind::LabelAddress:
        label_address_taken = true;
        return cc::ast_builder_label_address(
            c, label(static_cast<uint32_t>(n.value)));
    case SemanticNode::Kind::VtablePointerStore:
        return vtable_pointer_stores(n);
    case SemanticNode::Kind::Destroy: {
        uint32_t object = expression(n.a);
        if (!object)
            return 0;
        uint32_t vtt = subobject_vtt(n.a, n.at);
        if (failure.what)
            return 0;
        return special_call(n.entity_b(),
                            address_of(object, pointer_to(type_of(object))), {},
                            n.at, vtt);
    }
    case SemanticNode::Kind::DefaultMemberInitializer: {
        uint32_t bound = aggregate_this(n);
        if (!bound)
            return 0;
        uint32_t val = expression(n.a);
        if (!val)
            return 0;
        return comma(type_of(val), bound, val);
    }
    default:
        return fail("an expression of this kind", n.at);
    }
}

/* [dcl.init.aggr]/5.1: the `this` a default member initializer of an
   aggregate's element was analysed with (n.b), bound to the aggregate
   being initialized: a statement expression declaring it */
uint32_t CLowering::aggregate_this(const SemanticNode &n)
{
    if (!aggregate_object || !in_function)
        return fail("a default member initializer with no aggregate object",
                    n.at);
    EntityIndex this_e = n.entity_b();
    cc::AstQualifiedType this_t = pointer_to(aggregate_type);
    uint32_t this_sym = cc::ast_builder_symbol(
        c, cc::AstSymbolVariable, "", 0, this_t, cc::AstStorageAuto, 0, 1);
    symbols[this_e] = this_sym;
    std::array<uint32_t, 2> stmts = {
        c_declare(c, this_sym),
        c_statement(c, assign(this_t, c_variable(c, this_sym, this_t),
                              address_of(aggregate_object, this_t))),
    };
    return statement_expression(void_type, block(stmts.data(), 2));
}

} // namespace cplusplus::lowering
