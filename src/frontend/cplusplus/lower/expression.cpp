/* expression.cpp: expressions: each kind of semantic node as C (lower-internal.h) */
#include <array>
#include "lower-internal.h"

namespace cplusplus::lowering
{

/* [expr.const]/13: whether call n names an immediate function */
bool c_lowering::calls_immediate_function(const semantic_node &n) const
{
    uint32_t callee = n.a;
    while (callee && node(callee).kind == semantic_node::Kind::conversion)
        callee = node(callee).a;
    return callee && node(callee).kind == semantic_node::Kind::entity &&
           analysis.entity_table[node(callee).entity_a()].immediate;
}
uint32_t c_lowering::expression(uint32_t index)
{
    if (failure.what)
        return 0;
    for (size_t i = 0; i < saved_arguments.size(); i++)
        if (saved_arguments[i] == index)
            return saved_argument(i);
    at_result_object = index == result_object;
    if (at_result_object)
        result_object = 0;
    const semantic_node &n = node(index);
    switch (n.kind) {
    case semantic_node::Kind::constant:
        return constant(n);
    case semantic_node::Kind::string_literal:
        return string_literal(n);
    case semantic_node::Kind::source_location:
        return source_location(n);
    case semantic_node::Kind::predefined_name:
        return predefined_name(n);
    case semantic_node::Kind::default_argument:
        return default_argument(n);
    case semantic_node::Kind::statement_expression: {
        size_t mark = live.size();
        owned_array<uint32_t> items;
        const semantic_node &blk = node(n.a);
        block_items(blk.first, blk.count, items);
        const struct type &rt = record(n.type);
        bool is_void = rt.kind == type::Kind::fundamental &&
                       rt.fundamental == fundamental_type::void_;
        if (n.b && !is_void) {
            cc::ast_qualified_type t = type(n.type, n.at);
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
                items.append(cc::ast_builder_node(c, cc::AST_NODE_EXPRESSION, t,
                                                  c_variable(c, tmp, t), 0, 0,
                                                  0, 0));
            } else {
                items.append(cc::ast_builder_node(c, cc::AST_NODE_EXPRESSION, t,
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
    case semantic_node::Kind::entity: {
        entity_index e = n.entity_a();
        const entity &x = analysis.entity_table[e];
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
        cc::ast_builder_symbol_flags_add(c, s, cc::AST_SYMBOL_FLAG_USED);
        if (x.kind == entity::Kind::function)
            return make(cc::AST_NODE_VARIABLE, type(x.type, n.at), s, 0, 0, 0,
                        0);
        if (e == named_return && named_return)
            return result_node(type(x.type, n.at));
        if (indirect_parameter(e))
            /* the object at the address the caller passed */
            return dereference(c_variable(c, s, parameter_type(x.type, n.at)),
                               type(x.type, n.at));
        cc::ast_qualified_type t = type(x.type, n.at);
        uint32_t var = 0;
        if (needs_thread_wrapper(e)) {
            uint32_t address = thread_wrapper(e, n.at);
            if (!address)
                return 0;
            var = dereference(address, t);
        } else {
            var = c_variable(c, s, t);
        }
        if (!is_reference(x.type))
            return var;
        /* [dcl.ref]: a name of a reference is the object it refers to */
        uint8_t flags = cc::AST_NODE_FLAG_LVALUE;
        if (record(n.type).kind == type::Kind::function)
            flags = 0;
        return make(cc::AST_NODE_DEREFERENCE, type(n.type, n.at), var, 0, 0, 0,
                    flags);
    }
    case semantic_node::Kind::conversion: {
        uint32_t value = conversion(n);
        /* [ext:clang_vla] a cast to a variably modified type evaluates the
           bounds its type-id writes (as C's, [expr.cast]) */
        if (value && analysis.has_variable_bound(n.type) &&
            !analysis.has_variable_bound(node(n.a).type))
            return cc::ast_builder_vla_bounds_evaluated(c, type(n.type, n.at),
                                                        value);
        return value;
    }
    case semantic_node::Kind::unary: {
        uint32_t a = expression(n.a);
        if (!a)
            return 0;
        int op = c_operator(static_cast<preprocessing_op_or_punc>(n.op));
        if (op == lex::LEX_TOKEN_EXCLAMATION)
            return to_bool(make(cc::AST_NODE_UNARY,
                                cc::ast_builder_type_basic(cc::AST_TYPE_INT),
                                truth(a), 0, 0, lex::LEX_TOKEN_EXCLAMATION, 0));
        if (!op)
            return fail("a unary operator", n.at);
        return make(cc::AST_NODE_UNARY,
                    ast_unqualified_type(type(n.type, n.at)), a, 0, 0,
                    static_cast<uint16_t>(op), 0);
    }
    case semantic_node::Kind::address: {
        if (!is_glvalue(node(n.a)))
            /* the implicit object argument of a prvalue: [basic.lval]/7
               the temporary it is materialized into */
            return bind_reference(n);
        uint32_t a = object(n.a);
        if (!a)
            return 0;
        return address_of(a, type(n.type, n.at));
    }
    case semantic_node::Kind::indirection: {
        uint32_t a = expression(n.a);
        if (!a)
            return 0;
        uint8_t flags = cc::AST_NODE_FLAG_LVALUE;
        if (record(n.type).kind == type::Kind::function)
            flags = 0;
        return make(cc::AST_NODE_DEREFERENCE, type(n.type, n.at), a, 0, 0, 0,
                    flags);
    }
    case semantic_node::Kind::increment: {
        uint32_t a = object(n.a);
        if (!a)
            return 0;
        int op = cc::AST_NODE_PRE_INCREMENT;
        switch (static_cast<increment_kind>(n.op)) {
        case increment_kind::pre_increment:
            op = cc::AST_NODE_PRE_INCREMENT;
            break;
        case increment_kind::pre_decrement:
            op = cc::AST_NODE_PRE_DECREMENT;
            break;
        case increment_kind::post_increment:
            op = cc::AST_NODE_POST_INCREMENT;
            break;
        case increment_kind::post_decrement:
            op = cc::AST_NODE_POST_DECREMENT;
            break;
        }
        return make(op, ast_unqualified_type(type_of(a)), a, 0, 0, 0, 0);
    }
    case semantic_node::Kind::binary:
        return binary(n);
    case semantic_node::Kind::logical_and:
    case semantic_node::Kind::logical_or: {
        uint32_t a = expression(n.a);
        conditional_depth++;
        uint32_t b = expression(n.b);
        conditional_depth--;
        if (!a || !b)
            return 0;
        int op = cc::AST_NODE_LOGICAL_AND;
        if (n.kind == semantic_node::Kind::logical_or)
            op = cc::AST_NODE_LOGICAL_OR;
        return to_bool(make(op, cc::ast_builder_type_basic(cc::AST_TYPE_INT),
                            truth(a), truth(b), 0, 0, 0));
    }
    case semantic_node::Kind::assignment:
        return assignment(n);
    case semantic_node::Kind::conditional: {
        conditional_depth++;
        uint32_t lowered = conditional(n);
        conditional_depth--;
        return lowered;
    }
    case semantic_node::Kind::comma: {
        cc::ast_qualified_type t = type(n.type, n.at);
        /* [expr.comma]/1, [class.copy.elision]/1: a prvalue's result object
           is the right operand's: it is no temporary of its own */
        bool initializes = at_result_object;
        uint32_t a = discard_written(n.a);
        if (!is_glvalue(n)) {
            if (initializes)
                result_object = n.b;
            return comma(ast_unqualified_type(t), a, expression(n.b));
        }
        cc::ast_qualified_type pointer = pointer_to(t);
        uint32_t b = object(n.b);
        if (!b)
            return 0;
        uint32_t selected = comma(pointer, a, address_of(b, pointer));
        return dereference(selected, t);
    }
    case semantic_node::Kind::call:
        /* [expr.const]/13: an immediate invocation is its value (one of
           type void has none: nothing is left of it) */
        if (n.evaluation == constness::constant &&
            record(n.type).kind == type::Kind::fundamental &&
            record(n.type).fundamental == fundamental_type::void_)
            return cast(cc::ast_builder_integer(
                            c, cc::ast_builder_type_basic(cc::AST_TYPE_INT), 0),
                        void_type, cc::AST_CAST_VOID);
        if (n.evaluation == constness::constant)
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
    case semantic_node::Kind::subscript: {
        if (is_vector_kind(record(node(n.a).type).kind))
            return vector_lane(n);
        uint32_t a = expression(n.a), b = expression(n.b);
        if (!a || !b)
            return 0;
        return make(cc::AST_NODE_INDEX, type(n.type, n.at), a, to_ptrdiff(b), 0,
                    0, cc::AST_NODE_FLAG_LVALUE);
    }
    case semantic_node::Kind::member: {
        /* [expr.ref]/6.2: the member subobject; of a glvalue, the object
           it designates (an assignment's result is one) */
        uint32_t base = 0;
        if (is_glvalue(node(n.a)))
            base = object(n.a);
        else if (node(n.a).kind == semantic_node::Kind::initializer_list ||
                 node(n.a).kind == semantic_node::Kind::zero)
            base = temporary_object(n.a);
        else
            base = expression(n.a);
        if (!base)
            return 0;
        return member_access(n, base);
    }
    case semantic_node::Kind::member_pointer:
        return member_pointer(index);
    case semantic_node::Kind::member_pointer_access:
        return member_pointer_object(n);
    case semantic_node::Kind::zero:
        if (record(n.type).kind == type::Kind::pointer_to_member)
            return null_member_pointer(n.type, n.at);
        if (holds_data_member_pointer(n.type))
            return fail("a zero-initialized object with a pointer to data "
                        "member in it",
                        n.at);
        return make(cc::AST_NODE_ZERO, type(n.type, n.at), 0, 0, 0, 0, 0);
    case semantic_node::Kind::initializer_list:
        return initializer_list(n);
    case semantic_node::Kind::compound_literal: {
        /* [dcl.init.list]/5, [class.temporary]: an initializer_list's
           backing array whose elements have destructors: constructed in
           place and destroyed as one object, not built of temporaries
           copied in as bytes */
        qualified_type element;
        if (static_backing == &node(n.a))
            return static_array(n.a);
        if (collecting && !static_glvalue &&
            node(n.a).kind == semantic_node::Kind::initializer_list &&
            record(node(n.a).type).kind == type::Kind::array &&
            element_destructor(node(n.a).type, element))
            return array_temporary(n.a);
        return compound_literal(n.a);
    }
    case semantic_node::Kind::vector_shuffle: {
        if (n.op >= 15) {
            checked_span<const uint32_t> operands =
                analysis.semantics.items(n.first);
            std::array<uint32_t, 3> values = {0, 0, 0};
            for (uint32_t i = 0; i < n.count && i < 3; i++) {
                values[i] = expression(operands[i]);
                if (!values[i])
                    return 0;
            }
            return cc::ast_builder_x86_generic(
                c, semantic_analysis::x86_generic_builtin(n.op), values.data(),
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
        checked_span<const uint32_t> items = analysis.semantics.items(n.first);
        std::array<int32_t, 64> indices;
        for (uint32_t i = 0; i < n.count && i < 64; i++)
            indices[i] = static_cast<int32_t>(node(items[i]).value);
        return cc::ast_builder_shuffle_vector(
            c, ast_unqualified_type(type(n.type, n.at)), a, b, indices.data(),
            n.count);
    }
    case semantic_node::Kind::complex_value: {
        uint32_t re = expression(n.a);
        uint32_t im = expression(n.b);
        if (!re || !im)
            return 0;
        return cc::ast_builder_complex(
            c, ast_unqualified_type(type(n.type, n.at)), re, im);
    }
    case semantic_node::Kind::complex_part: {
        uint32_t v = expression(n.a);
        if (!v)
            return 0;
        return cc::ast_builder_complex_part(c, v, n.op);
    }
    case semantic_node::Kind::bind_reference:
        return bind_reference(n);
    case semantic_node::Kind::construct:
        /* [class.temporary]/4: one with a destructor is destroyed at the
           end of the full-expression */
        if (!n.a && !at_result_object &&
            analysis.entity_table[record(n.type).entity].details().destructor)
            return temporary_object(index);
        return construct(n);
    case semantic_node::Kind::new_object:
        return new_object(n);
    case semantic_node::Kind::array_size:
        return array_size(n);
    case semantic_node::Kind::variable_size:
        /* [ext:clang_vla] */
        return cc::ast_builder_sizeof_vla(c, type(n.computation, n.at));
    case semantic_node::Kind::delete_object:
        return delete_object(n);
    case semantic_node::Kind::throw_exception:
        return throw_expression(n);
    case semantic_node::Kind::exception_object:
        return exception_object(n);
    case semantic_node::Kind::array_count:
        if (!count_symbol)
            return fail("an array count outside new or delete", n.at);
        return c_variable(c, count_symbol, type(n.type, n.at));
    case semantic_node::Kind::array_index:
        if (!array_index_symbol)
            return fail("an array index outside an array loop", n.at);
        return c_variable(c, array_index_symbol,
                          cc::ast_builder_type_basic(cc::AST_TYPE_LONG));
    case semantic_node::Kind::allocated:
        if (!allocated_symbol)
            return fail("an allocated pointer outside new or delete", n.at);
        return c_variable(c, allocated_symbol, allocated_type);
    case semantic_node::Kind::va_arg_: {
        uint32_t list = expression(n.a);
        if (!list)
            return 0;
        return cc::ast_builder_node(c, cc::AST_NODE_VA_ARG,
                                    ast_unqualified_type(type(n.type, n.at)),
                                    list, 0, 0, 0, 0);
    }
    case semantic_node::Kind::label_address:
        return cc::ast_builder_label_address(
            c, label(static_cast<uint32_t>(n.value)));
    case semantic_node::Kind::vtable_pointer_store:
        return vtable_pointer_stores(n);
    case semantic_node::Kind::destroy: {
        uint32_t object = expression(n.a);
        if (!object)
            return 0;
        uint32_t vtt = 0;
        if (entity_index b = base_subobject_of(n.a))
            vtt = vtt_argument(b, n.at);
        if (failure.what)
            return 0;
        return special_call(n.entity_b(),
                            address_of(object, pointer_to(type_of(object))), {},
                            n.at, vtt);
    }
    case semantic_node::Kind::default_member_initializer: {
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
uint32_t c_lowering::aggregate_this(const semantic_node &n)
{
    if (!aggregate_object || !in_function)
        return fail("a default member initializer with no aggregate object",
                    n.at);
    entity_index this_e = n.entity_b();
    cc::ast_qualified_type this_t = pointer_to(aggregate_type);
    uint32_t this_sym = cc::ast_builder_symbol(
        c, cc::AST_SYMBOL_VARIABLE, "", 0, this_t, cc::AST_STORAGE_AUTO, 0, 1);
    symbols[this_e] = this_sym;
    std::array<uint32_t, 2> stmts = {
        c_declare(c, this_sym),
        c_statement(c, assign(this_t, c_variable(c, this_sym, this_t),
                              address_of(aggregate_object, this_t))),
    };
    return statement_expression(void_type, block(stmts.data(), 2));
}

} // namespace cplusplus::lowering
