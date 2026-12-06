/* operators-and-calls.cpp: operators, assignments, calls and conditionals (lower-internal.h) */
#include <array>
#include "lower-internal.h"
#include "frontend/cplusplus/builtin-registry.h"
#include <math.h>

namespace cplusplus::lowering
{

/* the C token of an operator */
int c_operator(preprocessing_op_or_punc op)
{
    switch (preprocessing_op_or_punc_primary(op)) {
    case preprocessing_op_or_punc::PLUS:
        return lex::LEX_TOKEN_PLUS;
    case preprocessing_op_or_punc::MINUS:
        return lex::LEX_TOKEN_MINUS;
    case preprocessing_op_or_punc::STAR:
        return lex::LEX_TOKEN_STAR;
    case preprocessing_op_or_punc::SLASH:
        return lex::LEX_TOKEN_SLASH;
    case preprocessing_op_or_punc::PERCENT:
        return lex::LEX_TOKEN_PERCENT;
    case preprocessing_op_or_punc::CARET:
        return lex::LEX_TOKEN_CARET;
    case preprocessing_op_or_punc::AMPERSAND:
        return lex::LEX_TOKEN_AMPERSAND;
    case preprocessing_op_or_punc::BAR:
        return lex::LEX_TOKEN_PIPE;
    case preprocessing_op_or_punc::LESS_LESS:
        return lex::LEX_TOKEN_LESS_LESS;
    case preprocessing_op_or_punc::GREATER_GREATER:
        return lex::LEX_TOKEN_GREATER_GREATER;
    case preprocessing_op_or_punc::EQUAL_EQUAL:
        return lex::LEX_TOKEN_EQUAL_EQUAL;
    case preprocessing_op_or_punc::EXCLAMATION_EQUAL:
        return lex::LEX_TOKEN_EXCLAMATION_EQUAL;
    case preprocessing_op_or_punc::LESS:
        return lex::LEX_TOKEN_LESS;
    case preprocessing_op_or_punc::GREATER:
        return lex::LEX_TOKEN_GREATER;
    case preprocessing_op_or_punc::LESS_EQUAL:
        return lex::LEX_TOKEN_LESS_EQUAL;
    case preprocessing_op_or_punc::GREATER_EQUAL:
        return lex::LEX_TOKEN_GREATER_EQUAL;
    case preprocessing_op_or_punc::TILDE:
        return lex::LEX_TOKEN_TILDE;
    case preprocessing_op_or_punc::EXCLAMATION:
        return lex::LEX_TOKEN_EXCLAMATION;
    /* a compound assignment's operator is the binary one */
    case preprocessing_op_or_punc::PLUS_EQUAL:
        return lex::LEX_TOKEN_PLUS;
    case preprocessing_op_or_punc::MINUS_EQUAL:
        return lex::LEX_TOKEN_MINUS;
    case preprocessing_op_or_punc::STAR_EQUAL:
        return lex::LEX_TOKEN_STAR;
    case preprocessing_op_or_punc::SLASH_EQUAL:
        return lex::LEX_TOKEN_SLASH;
    case preprocessing_op_or_punc::PERCENT_EQUAL:
        return lex::LEX_TOKEN_PERCENT;
    case preprocessing_op_or_punc::CARET_EQUAL:
        return lex::LEX_TOKEN_CARET;
    case preprocessing_op_or_punc::AMPERSAND_EQUAL:
        return lex::LEX_TOKEN_AMPERSAND;
    case preprocessing_op_or_punc::BAR_EQUAL:
        return lex::LEX_TOKEN_PIPE;
    case preprocessing_op_or_punc::LESS_LESS_EQUAL:
        return lex::LEX_TOKEN_LESS_LESS;
    case preprocessing_op_or_punc::GREATER_GREATER_EQUAL:
        return lex::LEX_TOKEN_GREATER_GREATER;
    default:
        return 0;
    }
}

bool is_comparison(int op)
{
    return op == lex::LEX_TOKEN_EQUAL_EQUAL ||
           op == lex::LEX_TOKEN_EXCLAMATION_EQUAL ||
           op == lex::LEX_TOKEN_LESS || op == lex::LEX_TOKEN_GREATER ||
           op == lex::LEX_TOKEN_LESS_EQUAL ||
           op == lex::LEX_TOKEN_GREATER_EQUAL;
}

/* [ext:gnu_vector_size] v[i]: the lane through a pointer to the first, as
   C's parser does (frontend/c/expression.cpp): the address of a vector
   object, the vector rvalue's bits in a temporary (AST_CAST_VECTOR_ADDRESS) */
uint32_t c_lowering::vector_lane(const semantic_node &n)
{
    cc::ast_qualified_type vector = type(node(n.a).type, n.at);
    cc::ast_qualified_type lane_pointer = pointer_to(type(n.type, n.at));
    uint32_t first = 0;
    if (is_glvalue(node(n.a))) {
        uint32_t object_node = object(n.a);
        if (!object_node)
            return 0;
        first = cast(address_of(object_node, pointer_to(vector)), lane_pointer,
                     cc::AST_CAST_POINTER_TO_POINTER);
    } else {
        uint32_t value = expression(n.a);
        if (!value)
            return 0;
        first = cast(value, lane_pointer, cc::AST_CAST_VECTOR_ADDRESS);
    }
    uint32_t index = expression(n.b);
    if (!first || !index)
        return 0;
    uint8_t flags = 0;
    if (is_glvalue(node(n.a)))
        flags = cc::AST_NODE_FLAG_LVALUE;
    /* (the vector's type with the index, as C's parser has it; aux 1: a
       vector of bool, whose lanes are bits) */
    uint16_t bits = 0;
    const struct type &vt = analysis.type_table[node(n.a).type.unqualified()];
    const struct type &lane = analysis.type_table[vt.operand.unqualified()];
    if (lane.kind == type::Kind::fundamental &&
        lane.fundamental == fundamental_type::bool_)
        bits = 1;
    return make(cc::AST_NODE_INDEX, type(n.type, n.at), first,
                to_ptrdiff(index), ast_unqualified_type(vector), bits, flags);
}

/*
 * [expr.spaceship]/4-7: p <=> q of arithmetic operands, the category object
 * its member's value is chosen by:
 *     (ta = p, tb = q, (category){ ta < tb ? less : ta == tb ? equivalent
 *                                  : ta > tb ? greater : unordered })
 * the values the program's <compare> gives its categories.
 */
uint32_t c_lowering::spaceship(const semantic_node &n)
{
    entity_index category = record(n.type).entity;
    const semantic_analysis::ordering_category *known =
        analysis.ordering_category_values(category);
    if (!known || !known->known)
        return fail("a three-way comparison of a category the program's "
                    "<compare> declares in a way not followed",
                    n.at);
    const int8_t *values = known->values;
    const entity &x = analysis.entity_table[category];
    entity_index member = analysis.class_members[x.first_member];
    class_type(category, n.at);
    cc::ast_qualified_type integer =
        cc::ast_builder_type_basic(cc::AST_TYPE_INT);
    cc::ast_qualified_type t = ast_unqualified_type(type(node(n.a).type, n.at));
    uint32_t p = expression(n.a), q = expression(n.b);
    if (!p || !q)
        return 0;
    uint32_t held_p = full_expression_temporary(t);
    uint32_t held_q = full_expression_temporary(t);
    auto left = [&] { return c_variable(c, held_p, t); };
    auto right = [&] { return c_variable(c, held_q, t); };
    auto compare = [&](preprocessing_op_or_punc op) {
        return make(cc::AST_NODE_BINARY, integer, left(), right(), 0,
                    static_cast<uint16_t>(c_operator(op)), 0);
    };
    auto constant_int = [&](int64_t v) {
        return cc::ast_builder_integer(c, integer, v);
    };
    uint32_t chosen = constant_int(values[3]);
    chosen = make(cc::AST_NODE_CONDITIONAL, integer,
                  compare(preprocessing_op_or_punc::GREATER),
                  constant_int(values[2]), chosen, 0, 0);
    chosen = make(cc::AST_NODE_CONDITIONAL, integer,
                  compare(preprocessing_op_or_punc::EQUAL_EQUAL),
                  constant_int(values[1]), chosen, 0, 0);
    chosen = make(cc::AST_NODE_CONDITIONAL, integer,
                  compare(preprocessing_op_or_punc::LESS),
                  constant_int(values[0]), chosen, 0, 0);
    cc::ast_qualified_type field =
        type(analysis.entity_table[member].type, n.at);
    chosen = cast(chosen, ast_unqualified_type(field), cc::AST_CAST_INTEGER);
    owned_array<uint32_t> values_list;
    while (values_list.size() < c_fields[member])
        values_list.append(0);
    values_list.append(chosen);
    auto value_count = static_cast<uint32_t>(values_list.size());
    uint32_t initializer =
        make(cc::AST_NODE_INITIALIZER, type(n.type, n.at), 0,
             cc::ast_builder_list(c, values_list.data(), value_count),
             value_count, 0, 0);
    uint32_t object = compound_literal_of(initializer, type(n.type, n.at));
    uint32_t stored_p = assign(t, left(), p);
    uint32_t stored_q = assign(t, right(), q);
    cc::ast_qualified_type result = type(n.type, n.at);
    return comma(ast_unqualified_type(result), comma(t, stored_p, stored_q),
                 object);
}

uint32_t c_lowering::binary(const semantic_node &n)
{
    if (n.op == static_cast<uint8_t>(preprocessing_op_or_punc::SPACESHIP) &&
        record(n.type).kind == type::Kind::class_type)
        return spaceship(n);
    int op = c_operator(static_cast<preprocessing_op_or_punc>(n.op));
    if (!op)
        return fail("a binary operator", n.at);
    /* [conv.ptr]/1: a null pointer value is distinct from every pointer to
       an object or function: the address of a variable or function that is
       not weak compared with one is known, as clang's code generator folds
       it (the variable is then not referenced) */
    if ((op == lex::LEX_TOKEN_EQUAL_EQUAL ||
         op == lex::LEX_TOKEN_EXCLAMATION_EQUAL) &&
        ((nonnull_address(n.a) && null_pointer(n.b)) ||
         (null_pointer(n.a) && nonnull_address(n.b))))
        return to_bool(cc::ast_builder_integer(
            c, cc::ast_builder_type_basic(cc::AST_TYPE_INT),
            static_cast<int64_t>(op == lex::LEX_TOKEN_EXCLAMATION_EQUAL)));
    if (record(node(n.a).type).kind == type::Kind::pointer_to_member)
        return member_pointer_equality(n, op);
    uint32_t a = expression(n.a), b = expression(n.b);
    if (!a || !b)
        return 0;
    if (is_comparison(op) && is_vector_kind(record(n.type).kind))
        /* [ext:gnu_vector_size] lane by lane: a signed integer vector */
        return make(cc::AST_NODE_BINARY, type(n.type, n.at), a, b, 0,
                    static_cast<uint16_t>(op), 0);
    if (is_comparison(op))
        return to_bool(make(cc::AST_NODE_BINARY,
                            cc::ast_builder_type_basic(cc::AST_TYPE_INT), a, b,
                            0, static_cast<uint16_t>(op), 0));
    cc::ast_qualified_type t = ast_unqualified_type(type(n.type, n.at));
    /* [expr.add]/4: a pointer and an integer; C has the pointer first and
       the integer as a ptrdiff_t */
    bool a_pointer = record(node(n.a).type).kind == type::Kind::pointer;
    bool b_pointer = record(node(n.b).type).kind == type::Kind::pointer;
    if (a_pointer && !b_pointer)
        b = to_ptrdiff(b);
    else if (b_pointer && !a_pointer) {
        uint32_t integer = a;
        a = b;
        b = to_ptrdiff(integer);
    }
    return make(cc::AST_NODE_BINARY, t, a, b, 0, static_cast<uint16_t>(op), 0);
}

/*
 * A trivial assignment of a class whose tail padding a derived class may
 * reuse ([abi:pod]): the left operand may be a base class subobject, so
 * only the class's data size is copied, as clang copies it:
 *     *(p = &a, *(struct { char d[dsize]; } *)p = *(... *)&b, p)
 * with p a temporary.
 */
uint32_t c_lowering::data_size_assignment(const semantic_node &n, uint32_t a,
                                          uint32_t b)
{
    if (!collecting)
        return fail("an assignment of a class with tail padding outside a "
                    "statement",
                    n.at);
    const entity &x = analysis.entity_table[record(n.type).entity];
    cc::ast_qualified_type t = ast_unqualified_type(type(n.type, n.at));
    cc::ast_qualified_type pointer = pointer_to(t);
    if (!(cc::ast_builder_ast(c)->nodes[b].flags & cc::AST_NODE_FLAG_LVALUE)) {
        /* [basic.lval]/7: materialize the source before copying its data. */
        uint32_t held = full_expression_temporary(t);
        uint32_t variable = c_variable(c, held, t);
        uint32_t stored = assign(t, variable, b);
        b = dereference(comma(pointer, stored, address_of(variable, pointer)),
                        t);
    }
    cc::ast_qualified_type byte = cc::ast_builder_type_basic(cc::AST_TYPE_CHAR);
    cc::ast_qualified_type view = cc::ast_builder_type_record(c, "", 0, false);
    cc::ast_qualified_type data =
        cc::ast_builder_type_array(c, byte, x.details().data_size, true);
    const char *field_name = "d";
    size_t field_length = 1;
    uint32_t no_alignment = 0;
    uint8_t not_packed = 0;
    int32_t no_width = -1;
    cc::ast_builder_type_record_complete(c, view, &data, &field_name,
                                         &field_length, &no_alignment,
                                         &not_packed, &no_width, 1);
    cc::ast_qualified_type view_pointer = pointer_to(view);
    uint32_t temporary = c_local(c, pointer);
    temporaries.append(c_declare(c, temporary));
    auto p = [&] { return c_variable(c, temporary, pointer); };
    auto as_view = [&](uint32_t address) {
        return dereference(
            cast(address, view_pointer, cc::AST_CAST_POINTER_TO_POINTER), view);
    };
    uint32_t stored = assign(pointer, p(), address_of(a, pointer));
    uint32_t copied =
        assign(view, as_view(p()), as_view(address_of(b, pointer)));
    uint32_t sequence =
        comma(pointer, stored,
              make(cc::AST_NODE_COMMA, pointer, copied, p(), 0, 0, 0));
    return dereference(sequence, t);
}

uint32_t c_lowering::assignment(const semantic_node &n)
{
    uint32_t a = object(n.a);
    uint32_t b = 0;
    /* (an array is not assignable: its list initializes it) */
    bool initializes = n.c || record(n.type).kind == type::Kind::array;
    if (a && initializes &&
        node(n.b).kind == semantic_node::Kind::initializer_list &&
        piecewise_initializer(n.b)) {
        /* [class.base.init]/9: the member built where it is, its
           constructed elements never copied; the value, the object */
        cc::ast_qualified_type t = ast_unqualified_type(type(n.type, n.at));
        uint32_t made = initialize_list_into(a, n.type, t, n.b);
        if (!made)
            return 0;
        cc::ast_qualified_type pointer = pointer_to(t);
        return dereference(comma(pointer, made, address_of(a, pointer)), t);
    }
    const semantic_node &right = node(n.b);
    if (a && n.c && right.kind == semantic_node::Kind::conditional && right.b &&
        !is_glvalue(right) && built_in_place(n.type) && side_effect_free(a)) {
        /* [expr.cond]/7, [dcl.init]/17.6.1: a member initialized from a
           conditional's prvalue of its class is built by the operand chosen
           (LLVM's IntervalMapOverlaps posA(b.empty() ? a.end() : a.find()):
           a copy of the bytes left its SmallVector pointing at a
           temporary's inline storage) */
        cc::ast_qualified_type t = ast_unqualified_type(type(n.type, n.at));
        uint32_t made = initialize_list_into(a, n.type, t, n.b);
        if (!made)
            return 0;
        cc::ast_qualified_type pointer = pointer_to(t);
        return dereference(comma(pointer, made, address_of(a, pointer)), t);
    }
    if (a && n.c && right.kind == semantic_node::Kind::construct && !right.a &&
        side_effect_free(a)) {
        /* [class.copy.elision]/1, [dcl.init]/17.6.1: a member initialized
           from a prvalue of its class (V8's text_builder_(TextBuilder{...}))
           is that object, its constructor called on the member: a
           temporary copied in as bytes would leave a SmallVector pointing
           at the temporary's inline storage */
        cc::ast_qualified_type t = ast_unqualified_type(type(n.type, n.at));
        uint32_t made = construct_at(right, a, 0, right.at);
        if (!made)
            return 0;
        cc::ast_qualified_type pointer = pointer_to(t);
        return dereference(comma(pointer, made, address_of(a, pointer)), t);
    }
    /* (n.d: a member's store of its initialization, subobject_store: the
       value is the member's, [dcl.init.aggr]/4.2, not a temporary) */
    bool destroyed =
        !n.c && n.d != 1 && !is_glvalue(right) &&
        record(right.type).kind == type::Kind::class_type &&
        analysis.entity_table[record(right.type).entity].details().destructor &&
        (right.kind == semantic_node::Kind::initializer_list ||
         right.kind == semantic_node::Kind::zero ||
         right.kind == semantic_node::Kind::conditional);
    if (destroyed)
        /* [class.temporary]/2, /4: the prvalue a built-in assignment reads
           is a temporary, destroyed at the end of the full-expression (a
           call's and a constructor's are made so where they are lowered) */
        b = temporary_object(n.b);
    else if (node(n.b).kind == semantic_node::Kind::initializer_list)
        /* [dcl.init.list]/3.4: a member's braced default member
           initializer ([class.base.init]/9.1): its object, copied in */
        b = compound_literal(n.b);
    else if (n.c)
        /* a member initialized from a prvalue of its class: that object
           ([class.copy.elision]/1, subobject_store) */
        b = initializer(n.b);
    else
        b = expression(n.b);
    if (!a || !b)
        return 0;
    cc::ast_qualified_type t = ast_unqualified_type(type(n.type, n.at));
    if (preprocessing_op_or_punc_primary(static_cast<preprocessing_op_or_punc>(
            n.op)) == preprocessing_op_or_punc::EQUAL) {
        const struct type &r = record(n.type);
        if (empty_object(n.type)) {
            /* [intro.object]/8: an empty class's byte may be another
               member's ([[no_unique_address]]): nothing is stored, whatever
               names the object (libc++'s __hash_function() = std::move(..)
               through a function's reference: a stored byte was the low one
               of the table's size); the right operand, then the left one,
               evaluated ([expr.ass]/1); the assignment's value, the object */
            cc::ast_qualified_type at = pointer_to(t);
            return dereference(comma(at, cast(b, void_type, cc::AST_CAST_VOID),
                                     address_of(a, at)),
                               t);
        }
        if (nontrivial_object(n.type) && cc::ast_builder_node_is_call(c, b) &&
            side_effect_free(a)) {
            /* (a member's initialization: the call's result built there,
               [dcl.init]/17.6.1, even with tail padding, which a
               constructor does not write (LLVM's AssumptionCache: its value
               handles hold their own addresses); the assignment's value,
               the object) */
            uint32_t into = store(t, n.type, a, b);
            if (!into)
                return 0;
            cc::ast_qualified_type at = pointer_to(t);
            return dereference(comma(at, into, address_of(a, at)), t);
        }
        if (r.kind == type::Kind::class_type &&
            analysis.entity_table[r.entity].details().data_size <
                analysis.entity_table[r.entity].details().size)
            return data_size_assignment(n, a, b);
        return assign(t, a, b);
    }
    int op = c_operator(static_cast<preprocessing_op_or_punc>(n.op));
    if (!op)
        return fail("an assignment operator", n.at);
    cc::ast_qualified_type computation = 0;
    if (record(node(n.a).type).kind == type::Kind::pointer) {
        computation = t;
        b = to_ptrdiff(b);
    } else
        computation = ast_unqualified_type(type(n.computation, n.at));
    return make(cc::AST_NODE_ASSIGN, t, a, b, computation,
                static_cast<uint16_t>(op), 0);
}

/* [expr.call]: a function called through a pointer; one that returns a
   reference returns its address */
/*
 * [ext:gnu_library_builtins] a call of a builtin of this front end that is
 * not the C front end's builtin node of its name (the registry's lowering):
 * the argument itself (__builtin_launder), the arguments evaluated and no
 * value (__builtin_assume_dereferenceable), a trap (__builtin_verbose_trap:
 * its message strings are no run-time operands), or the byte swap of the
 * argument's width (__builtin_bswapg).
 */
/*
 * C23 7.18.3-7.18.16 and [ext:clang_builtin_functions] __builtin_bitreverseg
 * of x of an unsigned type of W bits (at most 64), x held in a temporary:
 *     leading_zeros        clzg(x, W)          leading_ones   clzg(~x, W)
 *     trailing_ones        ctzg(~x, W)         count_zeros    W - popcountg(x)
 *     first_leading_zero   clzg(~x, -1) + 1    first_leading_one  clzg(x, -1) + 1
 *     first_trailing_zero  ctzg(~x, -1) + 1    first_trailing_one ctzg(x, -1) + 1
 *     bit_width            W - clzg(x, W)      has_single_bit popcountg(x) == 1
 *     bit_floor            x == 0 ? 0 : 1 << (W - 1 - clzg(x, 0))
 *     bit_ceil             x <= 1 ? 1 : s < W ? 1 << s : 0, s = W - clzg(x - 1, 0)
 *     bitreverse           __builtin_bitreverseW(x)
 * (~x and x - 1 in unsigned long long, converted back to x's type)
 */
uint32_t c_lowering::stdc_bits(const semantic_node &n, cc::ast_qualified_type t,
                               uint32_t argument)
{
    uint32_t callee = n.a;
    if (node(callee).kind == semantic_node::Kind::conversion)
        callee = node(callee).a;
    const gnu_builtin &row =
        gnu_builtin_at(analysis.entity_table[node(callee).entity_a()]
                           .details()
                           .gnu_builtin_row);
    cc::ast_qualified_type x_type = ast_unqualified_type(type_of(argument));
    uint64_t bytes = cc::ast_builder_type_size(c, x_type);
    if (bytes > 8)
        return fail("a C23 bit function (__builtin_stdc_*, "
                    "__builtin_bitreverseg) of a 128-bit integer outside a "
                    "constant expression",
                    n.at);
    auto width = static_cast<int64_t>(bytes * 8);
    cc::ast_qualified_type integer =
        cc::ast_builder_type_basic(cc::AST_TYPE_INT);
    cc::ast_qualified_type wide =
        cc::ast_builder_type_basic(cc::AST_TYPE_UNSIGNED_LONG_LONG);
    uint32_t held = full_expression_temporary(x_type);
    uint32_t stored = assign(x_type, c_variable(c, held, x_type), argument);
    auto x = [&] { return c_variable(c, held, x_type); };
    auto binary = [&](uint32_t l, uint32_t r, int op,
                      cc::ast_qualified_type u) {
        return make(cc::AST_NODE_BINARY, u, l, r, 0, static_cast<uint16_t>(op),
                    0);
    };
    auto number = [&](cc::ast_qualified_type u, int64_t value) {
        return cc::ast_builder_integer(c, u, value);
    };
    /* ~x and x - 1 of x's type */
    auto inverse = [&] {
        return cast(binary(cast(x(), wide, cc::AST_CAST_INTEGER),
                           number(wide, -1), lex::LEX_TOKEN_CARET, wide),
                    x_type, cc::AST_CAST_INTEGER);
    };
    auto count = [&](const char *name, uint32_t value, int64_t fallback) {
        std::array<uint32_t, 2> operands = {value, number(integer, fallback)};
        return cc::ast_builder_builtin_call(c, name, strlen(name), integer,
                                            operands.data(), 2);
    };
    auto plus_one = [&](uint32_t value) {
        return binary(value, number(integer, 1), lex::LEX_TOKEN_PLUS, integer);
    };
    auto power = [&](uint32_t shift) {
        return binary(number(wide, 1), shift, lex::LEX_TOKEN_LESS_LESS, wide);
    };
    uint32_t r = 0;
    switch (static_cast<builtin_stdc_op>(row.which)) {
    case builtin_stdc_op::leading_zeros:
        r = count("__builtin_clzg", x(), width);
        break;
    case builtin_stdc_op::leading_ones:
        r = count("__builtin_clzg", inverse(), width);
        break;
    case builtin_stdc_op::trailing_ones:
        r = count("__builtin_ctzg", inverse(), width);
        break;
    case builtin_stdc_op::first_leading_zero:
        r = plus_one(count("__builtin_clzg", inverse(), -1));
        break;
    case builtin_stdc_op::first_leading_one:
        r = plus_one(count("__builtin_clzg", x(), -1));
        break;
    case builtin_stdc_op::first_trailing_zero:
        r = plus_one(count("__builtin_ctzg", inverse(), -1));
        break;
    case builtin_stdc_op::first_trailing_one:
        r = plus_one(count("__builtin_ctzg", x(), -1));
        break;
    case builtin_stdc_op::count_zeros: {
        uint32_t ones = x();
        ones = cc::ast_builder_builtin_call(c, "__builtin_popcountg", 19,
                                            integer, &ones, 1);
        r = binary(number(integer, width), ones, lex::LEX_TOKEN_MINUS, integer);
        break;
    }
    case builtin_stdc_op::bit_width:
        r = binary(number(integer, width), count("__builtin_clzg", x(), width),
                   lex::LEX_TOKEN_MINUS, integer);
        break;
    case builtin_stdc_op::has_single_bit: {
        uint32_t ones = x();
        ones = cc::ast_builder_builtin_call(c, "__builtin_popcountg", 19,
                                            integer, &ones, 1);
        r = to_bool(binary(ones, number(integer, 1), lex::LEX_TOKEN_EQUAL_EQUAL,
                           integer));
        return comma(t, stored, r);
    }
    case builtin_stdc_op::bit_floor: {
        uint32_t shift =
            binary(number(integer, width - 1), count("__builtin_clzg", x(), 0),
                   lex::LEX_TOKEN_MINUS, integer);
        uint32_t zero =
            binary(x(), number(x_type, 0), lex::LEX_TOKEN_EQUAL_EQUAL, integer);
        r = make(cc::AST_NODE_CONDITIONAL, wide, zero, number(wide, 0),
                 power(shift), 0, 0);
        break;
    }
    case builtin_stdc_op::bit_ceil: {
        auto shift = [&] {
            uint32_t less =
                cast(binary(cast(x(), wide, cc::AST_CAST_INTEGER),
                            number(wide, 1), lex::LEX_TOKEN_MINUS, wide),
                     x_type, cc::AST_CAST_INTEGER);
            return binary(number(integer, width),
                          count("__builtin_clzg", less, 0),
                          lex::LEX_TOKEN_MINUS, integer);
        };
        uint32_t fits = binary(shift(), number(integer, width),
                               lex::LEX_TOKEN_LESS, integer);
        uint32_t above = make(cc::AST_NODE_CONDITIONAL, wide, fits,
                              power(shift()), number(wide, 0), 0, 0);
        uint32_t small =
            binary(cast(x(), wide, cc::AST_CAST_INTEGER), number(wide, 1),
                   lex::LEX_TOKEN_LESS_EQUAL, integer);
        r = make(cc::AST_NODE_CONDITIONAL, wide, small, number(wide, 1), above,
                 0, 0);
        break;
    }
    case builtin_stdc_op::bitreverse: {
        if (bytes == 1 &&
            record(node(analysis.semantics.items(n.first)[0]).type)
                    .fundamental == fundamental_type::bool_) {
            r = x();
            break;
        }
        const char *name = "__builtin_bitreverse8";
        cc::ast_qualified_type u =
            cc::ast_builder_type_basic(cc::AST_TYPE_UNSIGNED_CHAR);
        if (bytes == 2) {
            name = "__builtin_bitreverse16";
            u = cc::ast_builder_type_basic(cc::AST_TYPE_UNSIGNED_SHORT);
        } else if (bytes == 4) {
            name = "__builtin_bitreverse32";
            u = cc::ast_builder_type_basic(cc::AST_TYPE_UNSIGNED_INT);
        } else if (bytes == 8) {
            name = "__builtin_bitreverse64";
            u = wide;
        }
        uint32_t value = cast(x(), u, cc::AST_CAST_INTEGER);
        r = cc::ast_builder_builtin_call(c, name, strlen(name), u, &value, 1);
        break;
    }
    default:
        return fail("a C23 bit function of this front end", n.at);
    }
    if (!r)
        return fail("a C23 bit function the C front end has no builtin for",
                    n.at);
    r = cast(r, t, cc::AST_CAST_INTEGER);
    return comma(t, stored, r);
}

/* [ext:gnu_library_builtins] a call of a function of C language linkage with
   no definition that names an x86-64 instruction (_mm_pause, __rdtsc, ...) */
uint32_t c_lowering::x86_header_call(uint32_t function,
                                     const owned_array<uint32_t> &arguments)
{
    if (node(function).kind == semantic_node::Kind::conversion &&
        static_cast<conversion_kind>(node(function).op) ==
            conversion_kind::function_to_pointer)
        function = node(function).a;
    if (node(function).kind != semantic_node::Kind::entity)
        return 0;
    const entity &f = analysis.entity_table[node(function).entity_a()];
    if (f.kind != entity::Kind::function || !f.c_language_linkage ||
        f.defined || !f.name)
        return 0;
    size_t length = 0;
    const char *name = tokens.pp.identifier_spelling(f.name - 1, &length);
    return cc::ast_builder_x86_header_call(
        c, name, length, arguments.data(),
        static_cast<uint32_t>(arguments.size()));
}

/* [ext:gnu_library_builtins] the name of the library function the callee is:
   the C library's (C language linkage) or a __builtin_ one,
   without the prefix; null if it is neither */
const char *c_lowering::library_name(uint32_t function, size_t &length,
                                     bool &builtin)
{
    if (node(function).kind == semantic_node::Kind::conversion &&
        static_cast<conversion_kind>(node(function).op) ==
            conversion_kind::function_to_pointer)
        function = node(function).a;
    if (node(function).kind != semantic_node::Kind::entity)
        return nullptr;
    const entity &f = analysis.entity_table[node(function).entity_a()];
    if (f.kind != entity::Kind::function || !f.name)
        return nullptr;
    const char *name = tokens.pp.identifier_spelling(f.name - 1, &length);
    /* (a standard name defined here too, as clang; but its own sqrt) */
    if (f.defined && length >= 4 && !memcmp(name, "sqrt", 4))
        return nullptr;
    builtin = length > 10 && !memcmp(name, "__builtin_", 10);
    if (builtin) {
        name += 10;
        length -= 10;
    } else if (!f.c_language_linkage) {
        return nullptr;
    }
    return name;
}

uint32_t c_lowering::abs_call(uint32_t function,
                              const owned_array<uint32_t> &arguments)
{
    size_t length = 0;
    bool builtin = false;
    const char *name = library_name(function, length, builtin);
    if (!name || arguments.size() != 1)
        return 0;
    return cc::ast_builder_abs_call(c, name, length, arguments[0], builtin);
}

uint32_t c_lowering::forwarded_call(uint32_t function,
                                    cc::ast_qualified_type result,
                                    const owned_array<uint32_t> &arguments)
{
    size_t length = 0;
    bool builtin = false;
    const char *name = library_name(function, length, builtin);
    if (!name || builtin)
        return 0;
    return cc::ast_builder_library_forward(
        c, name, length, result, arguments.data(),
        static_cast<uint32_t>(arguments.size()));
}

uint32_t c_lowering::math_call(uint32_t function, uint32_t call)
{
    size_t length = 0;
    bool builtin = false;
    const char *name = library_name(function, length, builtin);
    if (!name)
        return 0;
    return cc::ast_builder_math_call(c, name, length, call, builtin);
}

uint32_t c_lowering::special_builtin(builtin_lowering lowering,
                                     const semantic_node &n,
                                     cc::ast_qualified_type t,
                                     const owned_array<uint32_t> &arguments)
{
    auto count = static_cast<uint32_t>(arguments.size());
    switch (lowering) {
    case builtin_lowering::identity:
        return arguments[0];
    case builtin_lowering::discard: {
        uint32_t all = 0;
        for (uint32_t i = 0; i < count; i++) {
            uint32_t one = cast(arguments[i], void_type, cc::AST_CAST_VOID);
            if (all)
                all = comma(void_type, all, one);
            else
                all = one;
        }
        if (!all)
            all = cast(cc::ast_builder_integer(
                           c, cc::ast_builder_type_basic(cc::AST_TYPE_INT), 0),
                       void_type, cc::AST_CAST_VOID);
        return all;
    }
    case builtin_lowering::trap:
        return cc::ast_builder_builtin_call(c, "__builtin_trap", 14, t, nullptr,
                                            0);
    case builtin_lowering::bswap: {
        /* the argument as the unsigned integer of its width, swapped, and
           the result as the argument's type */
        uint64_t bytes = cc::ast_builder_type_size(c, type_of(arguments[0]));
        if (bytes == 1)
            return arguments[0];
        const char *name = "__builtin_bswap16";
        cc::ast_qualified_type u =
            cc::ast_builder_type_basic(cc::AST_TYPE_UNSIGNED_SHORT);
        if (bytes == 4) {
            name = "__builtin_bswap32";
            u = cc::ast_builder_type_basic(cc::AST_TYPE_UNSIGNED_INT);
        } else if (bytes == 8) {
            name = "__builtin_bswap64";
            u = cc::ast_builder_type_basic(cc::AST_TYPE_UNSIGNED_LONG_LONG);
        }
        uint32_t x = cast(arguments[0], u, cc::AST_CAST_INTEGER);
        uint32_t swapped =
            cc::ast_builder_builtin_call(c, name, strlen(name), u, &x, 1);
        return cast(swapped, t, cc::AST_CAST_INTEGER);
    }
    case builtin_lowering::clear_padding: {
        /* [ext:clang_builtin_functions] zero every byte of the pointee object
           that no base or non-static data member occupies */
        if (!n.count)
            return cast(cc::ast_builder_integer(
                            c, cc::ast_builder_type_basic(cc::AST_TYPE_INT), 0),
                        void_type, cc::AST_CAST_VOID);
        uint32_t arg_node = analysis.semantics.items(n.first)[0];
        qualified_type ptr_type = node(arg_node).type;
        qualified_type pointee = record(ptr_type).operand;
        uint64_t total = cc::ast_builder_type_size(c, type(pointee, n.at));
        if (!total || record(pointee).kind != type::Kind::class_type)
            return cast(arguments[0], void_type, cc::AST_CAST_VOID);
        owned_array<uint8_t> covered;
        covered.resize(static_cast<size_t>(total));
        for (size_t i = 0; i < covered.size(); i++)
            covered[i] = 0;
        auto mark_type = [&](auto &&self, qualified_type qt,
                             uint64_t base_off) -> void {
            const struct type &rt = record(qt);
            if (rt.kind == type::Kind::array && rt.bound_known) {
                uint64_t elem_size =
                    cc::ast_builder_type_size(c, type(rt.operand, n.at));
                for (uint64_t i = 0; i < rt.bound; i++)
                    self(self, rt.operand, base_off + i * elem_size);
                return;
            }
            if (rt.kind == type::Kind::class_type) {
                entity_index ce = rt.entity;
                const entity &cx = analysis.entity_table[ce];
                for (entity_index base_index : analysis.bases_of(cx)) {
                    const entity &b = analysis.entity_table[base_index];
                    if (!b.virtual_base)
                        self(self, b.type, base_off + b.details().offset);
                }
                for (entity_index me : analysis.members_of(cx)) {
                    const entity &mx = analysis.entity_table[me];
                    if (mx.bit_field) {
                        uint64_t start_byte =
                            (base_off * 8 + mx.details().offset) / 8;
                        uint64_t end_byte =
                            (base_off * 8 + mx.details().offset +
                             mx.details().bit_width + 7) /
                            8;
                        for (uint64_t b = start_byte; b < end_byte && b < total;
                             b++)
                            covered[static_cast<size_t>(b)] = 1;
                    } else {
                        self(self, mx.type, base_off + mx.details().offset);
                    }
                }
                return;
            }
            uint64_t sz = cc::ast_builder_type_size(c, type(qt, n.at));
            for (uint64_t b = 0; b < sz && base_off + b < total; b++)
                covered[static_cast<size_t>(base_off + b)] = 1;
        };
        mark_type(mark_type, pointee, 0);
        cc::ast_qualified_type u8 =
            cc::ast_builder_type_basic(cc::AST_TYPE_UNSIGNED_CHAR);
        cc::ast_qualified_type u8p = pointer_to(u8);
        cc::ast_qualified_type sz_t =
            cc::ast_builder_type_basic(cc::AST_TYPE_LONG);
        uint32_t base_ptr =
            cast(arguments[0], u8p, cc::AST_CAST_POINTER_TO_POINTER);
        uint32_t tmp = c_local(c, u8p);
        owned_array<uint32_t> stmts;
        stmts.append(c_declare(c, tmp));
        stmts.append(
            c_statement(c, assign(u8p, c_variable(c, tmp, u8p), base_ptr)));
        uint32_t zero = cc::ast_builder_integer(c, u8, 0);
        for (uint64_t off = 0; off < total; off++) {
            if (covered[static_cast<size_t>(off)])
                continue;
            uint32_t ptr = c_variable(c, tmp, u8p);
            if (off)
                ptr = make(
                    cc::AST_NODE_BINARY, u8p, ptr,
                    cc::ast_builder_integer(c, sz_t, static_cast<int64_t>(off)),
                    0, lex::LEX_TOKEN_PLUS, 0);
            stmts.append(
                c_statement(c, assign(u8, dereference(ptr, u8), zero)));
        }
        return statement_expression(void_type, block(stmts));
    }
    case builtin_lowering::refuse:
        return fail("__builtin_is_within_lifetime outside a constant "
                    "expression",
                    n.at);
    case builtin_lowering::stdc_bits:
        return stdc_bits(n, t, arguments[0]);
    case builtin_lowering::vtable_pointer: {
        /* the virtual table pointer is the first word of the object
           ([abi:vtable]): loaded through a pointer to a const void * */
        cc::ast_qualified_type word = t;
        uint32_t slot = cast(arguments[0], pointer_to(word),
                             cc::AST_CAST_POINTER_TO_POINTER);
        return dereference(slot, word);
    }
    case builtin_lowering::align: {
        /* [ext:clang_builtin_functions] an integer or pointer operand and
           an alignment a (held when it is no constant): in unsigned long
           long, (x + (a - 1)) & ~(a - 1), x & ~(a - 1), or
           (x & (a - 1)) == 0, converted back (a pointer: from its address) */
        uint32_t callee = n.a;
        if (node(callee).kind == semantic_node::Kind::conversion)
            callee = node(callee).a;
        const gnu_builtin &row =
            gnu_builtin_at(analysis.entity_table[node(callee).entity_a()]
                               .details()
                               .gnu_builtin_row);
        checked_span<const uint32_t> items = analysis.semantics.items(n.first);
        bool pointer = record(node(items[0]).type).kind == type::Kind::pointer;
        uint32_t alignment = items[1];
        while (node(alignment).kind == semantic_node::Kind::conversion)
            alignment = node(alignment).a;
        cc::ast_qualified_type wide =
            cc::ast_builder_type_basic(cc::AST_TYPE_UNSIGNED_LONG_LONG);
        cc::ast_qualified_type narrow =
            cc::ast_builder_type_basic(cc::AST_TYPE_INT);
        auto binary = [&](uint32_t l, uint32_t r, int op,
                          cc::ast_qualified_type type_) {
            return make(cc::AST_NODE_BINARY, type_, l, r, 0,
                        static_cast<uint16_t>(op), 0);
        };
        /* a - 1 and ~(a - 1) */
        uint32_t stored = 0;
        uint32_t held = 0;
        uint64_t av = node(alignment).value;
        bool constant = node(alignment).kind == semantic_node::Kind::constant;
        uint32_t x = arguments[0];
        if (pointer)
            x = cast(x, wide, cc::AST_CAST_POINTER_TO_INTEGER);
        else
            x = cast(x, wide, cc::AST_CAST_INTEGER);
        if (!constant) {
            /* (the operand first, as the arguments are evaluated) */
            uint32_t operand = full_expression_temporary(wide);
            held = full_expression_temporary(wide);
            stored =
                comma(wide, assign(wide, c_variable(c, operand, wide), x),
                      assign(wide, c_variable(c, held, wide),
                             cast(arguments[1], wide, cc::AST_CAST_INTEGER)));
            x = c_variable(c, operand, wide);
        }
        auto low = [&] {
            if (constant)
                return cc::ast_builder_integer(c, wide,
                                               static_cast<int64_t>(av - 1));
            return binary(c_variable(c, held, wide),
                          cc::ast_builder_integer(c, wide, 1),
                          lex::LEX_TOKEN_MINUS, wide);
        };
        auto high = [&] {
            return binary(low(), cc::ast_builder_integer(c, wide, -1),
                          lex::LEX_TOKEN_CARET, wide);
        };
        uint32_t r = 0;
        if (row.which == 2) {
            uint32_t rest = binary(x, low(), lex::LEX_TOKEN_AMPERSAND, wide);
            r = to_bool(binary(rest, cc::ast_builder_integer(c, wide, 0),
                               lex::LEX_TOKEN_EQUAL_EQUAL, narrow));
        } else {
            if (row.which == 0)
                x = binary(x, low(), lex::LEX_TOKEN_PLUS, wide);
            x = binary(x, high(), lex::LEX_TOKEN_AMPERSAND, wide);
            if (pointer)
                r = cast(x, t, cc::AST_CAST_INTEGER_TO_POINTER);
            else
                r = cast(x, t, cc::AST_CAST_INTEGER);
        }
        if (stored)
            return comma(t, stored, r);
        return r;
    }
    case builtin_lowering::node:
        break;
    }
    return fail("a builtin of this front end", 0);
}

bool c_lowering::unevaluated_temporaries(const semantic_node &n)
{
    uint32_t callee = n.a;
    if (node(callee).kind == semantic_node::Kind::conversion)
        callee = node(callee).a;
    if (n.count != 1 || node(callee).kind != semantic_node::Kind::entity)
        return false;
    uint16_t row = analysis.entity_table[entity_index_in(node(callee).a)]
                       .details()
                       .gnu_builtin_row;
    if (!row || gnu_builtin_at(row).fold != builtin_fold::constant_p)
        return false;
    /* (lowered to see what it would make, then forgotten) */
    size_t first = temporaries.size();
    size_t first_destruction = destructions.size();
    uint32_t operand = expression(analysis.semantics.items(n.first)[0]);
    bool made = operand && destructions.size() > first_destruction;
    temporaries.resize(first);
    destructions.resize(first_destruction);
    return made;
}

/*
 * [class.copy.assign]/9, /12: a call of a trivial assignment operator
 * (x.operator=(y), B::operator=(y)) copies the object representation, as
 * the built-in assignment does; no function is called, as clang calls
 * none.  [expr.call]/8: the object expression first; its value, the object.
 */
uint32_t c_lowering::trivial_assignment_call(const semantic_node &n)
{
    if (!collecting)
        return fail("a call of a trivial assignment operator outside a "
                    "statement",
                    n.at);
    uint32_t object = expression(n.b);
    if (!object)
        return 0;
    uint32_t source = expression(analysis.semantics.items(n.first)[0]);
    if (!source)
        return 0;
    cc::ast_qualified_type t = ast_unqualified_type(type(n.type, n.at));
    cc::ast_qualified_type pointer = pointer_to(t);
    uint32_t right_first = 0;
    if (n.d && !side_effect_free(source)) {
        /* [expr.ass]/1: an operator's right operand before its left */
        cc::ast_qualified_type st = type_of(source);
        uint32_t from = c_local(c, st);
        temporaries.append(c_declare(c, from));
        right_first = assign(st, c_variable(c, from, st), source);
        source = c_variable(c, from, st);
    }
    uint32_t held = c_local(c, pointer);
    temporaries.append(c_declare(c, held));
    auto p = [&] { return c_variable(c, held, pointer); };
    uint32_t stored = assign(
        pointer, p(), cast(object, pointer, cc::AST_CAST_POINTER_TO_POINTER));
    if (right_first)
        stored = comma(pointer, right_first, stored);
    uint32_t from =
        dereference(cast(source, pointer, cc::AST_CAST_POINTER_TO_POINTER), t);
    const entity &x = analysis.entity_table[record(n.type).entity];
    uint32_t copied = 0;
    if (empty_object(n.type))
        /* nothing is stored */
        copied = cast(address_of(from, pointer), void_type, cc::AST_CAST_VOID);
    else if (x.details().data_size < x.details().size)
        copied = data_size_assignment(n, dereference(p(), t), from);
    else
        copied = assign(t, dereference(p(), t), from);
    if (!copied)
        return 0;
    uint32_t then = make(cc::AST_NODE_COMMA, pointer, copied, p(), 0, 0, 0);
    return dereference(comma(pointer, stored, then), t);
}

uint32_t c_lowering::call(const semantic_node &n)
{
    /* [ext:gnu_library_builtins] __builtin_constant_p's operand is not
       evaluated: one that would make temporaries with destructors (Catch's
       CHECK) answers false, nothing of it lowered into the program */
    if (unevaluated_temporaries(n))
        return cc::ast_builder_integer(
            c, cc::ast_builder_type_basic(cc::AST_TYPE_INT), 0);
    qualified_type function_type = node(n.a).type;
    if (n.b && !n.c && n.count == 1 &&
        node(n.a).kind == semantic_node::Kind::entity &&
        analysis.entity_table[node(n.a).entity_a()].trivial_assignment)
        return trivial_assignment_call(n);
    uint32_t callee = 0;
    uint32_t builtin = 0;
    bool untyped_builtin = false;
    builtin_lowering lowering = builtin_lowering::node;
    owned_array<uint32_t> arguments;
    /* a call through a pointer to member function: its statements
       first ([expr.mptr.oper]/6) */
    owned_array<uint32_t> through;
    uint32_t before_call = 0;
    bool member_pointer_call =
        node(n.a).kind == semantic_node::Kind::member_pointer_access;
    /* a result built where it is used ([class.copy.elision]/1) comes
       from the call itself, no statement expression's copy of it: the
       values held for the call are then temporaries of the
       full-expression, assigned by comma operands */
    bool in_place = false;
    /* the function named, called without virtual dispatch */
    entity_index direct_callee = {};
    if (member_pointer_call) {
        in_place = built_in_place(record(function_type).operand);
        if (in_place && !in_function)
            return fail("a call through a pointer to member function "
                        "returning a class by address outside a function",
                        n.at);
        uint32_t object = 0;
        callee = member_function_call(n, through, object, in_place);
        if (!callee)
            return 0;
        arguments.append(object);
    } else if (n.c) {
        /* [class.virtual]/16: the final overrider, the function pointer in
           the object's virtual table at the function's slot
           ([abi:vtable-components]); the object's address is read twice,
           so it is lowered twice when that has no effect, else held */
        reread r;
        uint32_t first = read_first(n.b, r,
                                    "a virtual call on an object whose "
                                    "address has side effects outside a "
                                    "statement");
        if (!first)
            return 0;
        /* held: stored before the call, read for the callee and the
           argument */
        if (r.symbol)
            before_call = first;
        uint32_t object = read_again(r);
        uint32_t again = read_again(r);
        callee = virtual_function(node(n.a).entity_a(), again, n.at);
        if (!callee)
            return 0;
        arguments.append(object);
    } else {
        /* [ext:gnu_library_builtins] __builtin_is_constant_evaluated()
           evaluated at run time: false ([meta.const.eval]/1) */
        uint32_t named = n.a;
        if (node(named).kind == semantic_node::Kind::conversion &&
            static_cast<conversion_kind>(node(named).op) ==
                conversion_kind::function_to_pointer)
            named = node(named).a;
        if (node(named).kind == semantic_node::Kind::entity &&
            (analysis.entity_table[node(named).entity_a()].gnu_flags &
             GnuFlag::is_constant_evaluated))
            return cc::ast_builder_integer(
                c,
                ast_unqualified_type(type(record(function_type).operand, n.at)),
                0);
        if (node(named).kind == semantic_node::Kind::entity &&
            (analysis.entity_table[node(named).entity_a()].gnu_flags &
             GnuFlag::coroutine_builtin)) {
            checked_span<const uint32_t> items =
                analysis.semantics.items(n.first);
            uint32_t seq = 0;
            uint32_t first_arg = 0;
            for (uint32_t i = 0; i < n.count; i++) {
                uint32_t a = expression(items[i]);
                if (!a)
                    return 0;
                if (i == 0)
                    first_arg = a;
                if (seq)
                    seq = make(cc::AST_NODE_COMMA, type_of(a), seq, a, 0, 0, 0);
                else
                    seq = a;
            }
            cc::ast_qualified_type rtype =
                ast_unqualified_type(type(n.type, n.at));
            const struct type &rt = analysis.type_table[n.type.unqualified()];
            if (rt.kind == type::Kind::fundamental &&
                rt.fundamental == fundamental_type::void_) {
                if (seq)
                    return cast(seq, rtype, cc::AST_CAST_VOID);
                return cast(
                    cc::ast_builder_integer(
                        c, cc::ast_builder_type_basic(cc::AST_TYPE_INT), 0),
                    rtype, cc::AST_CAST_VOID);
            }
            uint32_t result = 0;
            if (n.count == 0 && rt.kind == type::Kind::pointer) {
                if (!noop_coro_symbol) {
                    static const char nm[] = "__NoopCoro_ResumeDestroy";
                    noop_coro_symbol = local_function(nm, sizeof nm - 1);
                    cc::ast_builder_symbol_body(
                        c, noop_coro_symbol,
                        make(cc::AST_NODE_BLOCK, 0, 0, 0, 0, 0, 0));
                    cc::ast_builder_symbol_flags_add(
                        c, noop_coro_symbol, cc::AST_SYMBOL_FLAG_DEFINED);
                }
                cc::ast_qualified_type fn_t = cc::ast_builder_type_function(
                    c, void_type, nullptr, 0, false);
                uint32_t fn_ref = c_variable(c, noop_coro_symbol, fn_t);
                result = cast(address_of(fn_ref, pointer_to(fn_t)), rtype,
                              cc::AST_CAST_POINTER_TO_POINTER);
            } else if (n.count == 3 && first_arg) {
                result = first_arg;
            } else {
                int ck = cc::AST_CAST_INTEGER;
                if (rt.kind == type::Kind::pointer)
                    ck = cc::AST_CAST_INTEGER_TO_POINTER;
                result = cast(
                    cc::ast_builder_integer(
                        c, cc::ast_builder_type_basic(cc::AST_TYPE_INT), 0),
                    rtype, ck);
            }
            if (seq && result != first_arg)
                return make(cc::AST_NODE_COMMA, rtype, seq, result, 0, 0, 0);
            return result;
        }
        /* [impl.clang] std::move, std::forward, std::addressof and the
           other library builtins: the argument's object, no function call
           emitted (the definition is not instantiated) */
        if (node(named).kind == semantic_node::Kind::entity && n.count == 1 &&
            analysis.cxx_library_builtin(node(named).entity_a())) {
            checked_span<const uint32_t> items =
                analysis.semantics.items(n.first);
            uint32_t arg = expression(items[0]);
            if (!arg)
                return 0;
            cc::ast_qualified_type rtype = type(n.type, n.at);
            cc::ast_qualified_type want = pointer_to(rtype);
            /* (addressof: the address is the value) */
            if (n.category == value_category::prvalue)
                want = rtype;
            if (type_of(arg) != want)
                arg = cast(arg, want, cc::AST_CAST_POINTER_TO_POINTER);
            if (n.category == value_category::prvalue)
                return arg;
            return dereference(arg, rtype);
        }
        /* [impl.clang] constant-fold __builtin_sqrt / __builtin_ceill on
           floating-point literals (no libm call emitted).  Only the
           builtins themselves: a program's own sqrt (in any namespace, or
           the library's ::sqrt) is another entity and is called. */
        if (node(named).kind == semantic_node::Kind::entity && n.count == 1 &&
            (analysis.entity_table[node(named).entity_a()].gnu_flags &
             GnuFlag::library_function)) {
            owned_buffer fn_name;
            spelling(node(named).entity_a(), fn_name);
            checked_span<const uint32_t> items =
                analysis.semantics.items(n.first);
            const semantic_node &a0 = node(items[0]);
            if (a0.kind == semantic_node::Kind::constant &&
                record(a0.type).kind == type::Kind::fundamental &&
                (record(a0.type).fundamental == fundamental_type::double_ ||
                 record(a0.type).fundamental ==
                     fundamental_type::long_double)) {
                /* (the builtin's entity may be spelled by its library
                   name) */
                bool is_sqrt =
                    (fn_name.size() == 14 &&
                     !memcmp(fn_name.data(), "__builtin_sqrt", 14)) ||
                    (fn_name.size() == 4 && !memcmp(fn_name.data(), "sqrt", 4));
                bool is_ceill =
                    (fn_name.size() == 15 &&
                     !memcmp(fn_name.data(), "__builtin_ceill", 15)) ||
                    (fn_name.size() == 5 &&
                     !memcmp(fn_name.data(), "ceill", 5));
                if (is_sqrt || is_ceill) {
                    owned_buffer lit;
                    analysis.token_spelling(a0.at, lit.get());
                    if (lit.size()) {
                        common::buffer_append(lit.get(), "", 1);
                        long double v = strtold(lit.data(), nullptr);
                        if (is_sqrt && v >= 0.0L)
                            v = sqrtl(v);
                        else if (is_ceill)
                            v = ceill(v);
                        else
                            is_sqrt = false;
                        if (is_sqrt || is_ceill) {
                            owned_buffer out;
                            common::buffer_format_append(out.get(), "%.21Lg",
                                                         v);
                            return cc::ast_builder_floating_literal(
                                c, type(n.type, n.at), out.data(), out.size());
                        }
                    }
                }
            }
        }
        if (node(named).kind == semantic_node::Kind::entity &&
            (analysis.entity_table[node(named).entity_a()].gnu_flags &
             GnuFlag::compiler_builtin))
        /* [ext:gnu_library_builtins] no function: the C front end's
               builtin node, made below */
        {
            builtin = analysis.entity_table[node(named).entity_a()].name;
            uint16_t row = analysis.entity_table[node(named).entity_a()]
                               .details()
                               .gnu_builtin_row;
            untyped_builtin = row && gnu_builtin_untyped(row);
            if (row)
                lowering = gnu_builtin_at(row).lower;
        } else {
            /* [expr.call]/8: "The postfix-expression is sequenced before
               each expression in the expression-list": the object
               expression of a static member's call (a comma's left operand,
               [expr.ref]/1) is evaluated before the arguments, which C
               leaves unsequenced with the function designator */
            uint32_t function = n.a;
            if (node(named).kind == semantic_node::Kind::entity)
                direct_callee = node(named).entity_a();
            if (node(named).kind == semantic_node::Kind::comma) {
                before_call = discard(node(named).a);
                if (!before_call)
                    return 0;
                function = node(named).b;
                function_type = node(function).type;
            }
            callee = expression(function);
            if (!callee)
                return 0;
            if (record(function_type).kind == type::Kind::pointer)
                function_type = record(function_type).operand;
            else
                callee = cast(callee, pointer_to(type_of(callee)),
                              cc::AST_CAST_FUNCTION_DECAY);
        }
        if (n.b) {
            /* the implicit object argument: the object's address, the
               function's first parameter */
            uint32_t object = expression(n.b);
            if (!object)
                return 0;
            arguments.append(object);
        }
    }
    checked_span<const uint32_t> items = analysis.semantics.items(n.first);
    const struct type &ft = record(function_type);
    checked_span<const qualified_type> parameters =
        analysis.type_table.parameters(function_type.unqualified());
    for (uint32_t i = 0; i < n.count; i++) {
        uint32_t a = 0;
        const semantic_node &item = node(items[i]);
        if (item.kind == semantic_node::Kind::entity && item.op) {
            /* a closure's __invoke: the address its caller passed */
            a = handed_on_argument(item, parameters[i], n.at);
        } else if (i < ft.parameter_count && collecting &&
                   nontrivial_object(parameters[i]))
            a = class_argument(items[i], parameters[i], n.at);
        else if (i < ft.parameter_count && passed_indirectly(parameters[i]))
            a = indirect_argument(items[i], parameters[i], n.at);
        else if (node(items[i]).kind == semantic_node::Kind::initializer_list)
            /* a class's object initialized by a braced-init-list
               ([dcl.init.list]/3.4): its value */
            a = compound_literal(items[i]);
        else if (builtin && node(items[i]).evaluation == constness::constant &&
                 record(node(items[i]).type).kind == type::Kind::fundamental &&
                 record(node(items[i]).type).fundamental ==
                     fundamental_type::int_)
            /* a builtin's immediate operand may be a constexpr variable,
               no constant to C: its value */
            a = cc::ast_builder_integer(
                c, type(node(items[i]).type, n.at),
                static_cast<int64_t>(node(items[i]).value));
        else
            a = expression(items[i]);
        if (!a)
            return 0;
        arguments.append(a);
    }
    /* (a class parameter by value is an object of its own, not held) */
    if (n.d && arguments.size() == 2 && collecting && n.count &&
        n.count <= ft.parameter_count &&
        record(parameters[n.count - 1]).kind != type::Kind::class_type &&
        !side_effect_free(arguments[1])) {
        /* [expr.ass]/1, [over.match.oper]/2: an assignment operator's right
           operand, held, is evaluated before its left: C leaves a call's
           arguments unsequenced (LLVM's Map[I] = calculate(...): the
           reference to the element taken before the call grew the map) */
        cc::ast_qualified_type st = type_of(arguments[1]);
        uint32_t from = c_local(c, st);
        temporaries.append(c_declare(c, from));
        uint32_t first = assign(st, c_variable(c, from, st), arguments[1]);
        arguments[0] = comma(type_of(arguments[0]), first, arguments[0]);
        arguments[1] = c_variable(c, from, st);
    }
    qualified_type result = record(function_type).operand;
    /* an atomic builtin's type is by its arguments: the call's */
    if (untyped_builtin)
        result = n.type;
    cc::ast_qualified_type t = ast_unqualified_type(type(result, n.at));
    auto count = static_cast<uint32_t>(arguments.size());
    uint32_t made = 0;
    if (builtin && lowering != builtin_lowering::node) {
        made = special_builtin(lowering, n, t, arguments);
        if (!made)
            return 0;
    } else if (builtin) {
        size_t length = 0;
        const char *spelling =
            tokens.pp.identifier_spelling(builtin - 1, &length);
        made = cc::ast_builder_builtin_call(c, spelling, length, t,
                                            arguments.data(), count);
    } else {
        made = x86_header_call(n.a, arguments);
        if (!made)
            made = abs_call(n.a, arguments);
        if (!made)
            made = forwarded_call(n.a, t, arguments);
        if (!made) {
            note_call_may_throw(direct_callee, function_type);
            made = make(cc::AST_NODE_CALL, t, callee,
                        cc::ast_builder_list(c, arguments.data(), count), count,
                        0, 0);
            psabi_call(n, made);
            if (uint32_t computed = math_call(n.a, made))
                made = computed;
        }
    }
    if (member_pointer_call && in_place) {
        for (size_t i = through.size(); i; i--)
            made = comma(t, through[i - 1], made);
    } else if (member_pointer_call) {
        through.append(cc::ast_builder_node(c, cc::AST_NODE_EXPRESSION, t, made,
                                            0, 0, 0, 0));
        made = statement_expression(t, block(through));
    }
    if (before_call)
        made = comma(t, before_call, made);
    if (!is_reference(result))
        return made;
    return dereference(made, type(n.type, n.at));
}

/* [ext:gnu_conditional_omitted] a ? : c: the first operand, evaluated once
   (n.d), is the result when it is nonzero.  C's conditional has the same
   form (no second operand); a glvalue's address is held while its value is
   tested */
uint32_t c_lowering::conditional_omitted(const semantic_node &n,
                                         cc::ast_qualified_type t)
{
    if (!is_glvalue(n)) {
        uint32_t value = expression(n.d), otherwise = expression(n.c);
        if (!value || !otherwise)
            return 0;
        return make(cc::AST_NODE_CONDITIONAL, ast_unqualified_type(t), value, 0,
                    otherwise, 0, 0);
    }
    if (!in_function)
        return fail("a conditional with an omitted operand and an lvalue "
                    "result outside a function",
                    n.at);
    cc::ast_qualified_type pointer = pointer_to(t);
    uint32_t first = object(n.d), second = object(n.c);
    if (!first || !second)
        return 0;
    uint32_t symbol = c_local(c, pointer);
    auto held = [&] { return c_variable(c, symbol, pointer); };
    std::array<uint32_t, 3> items;
    items[0] = c_declare(c, symbol);
    items[1] =
        c_statement(c, assign(pointer, held(), address_of(first, pointer)));
    /* the first operand where it is nonzero, else the other's address */
    uint32_t selected =
        make(cc::AST_NODE_CONDITIONAL, pointer, dereference(held(), t), held(),
             address_of(second, pointer), 0, 0);
    items[2] = cc::ast_builder_node(c, cc::AST_NODE_EXPRESSION, pointer,
                                    selected, 0, 0, 0, 0);
    return dereference(statement_expression(pointer, block(items.data(), 3)),
                       t);
}

/* [expr.cond] */
uint32_t c_lowering::conditional(const semantic_node &n)
{
    cc::ast_qualified_type t = type(n.type, n.at);
    if (!n.b)
        return conditional_omitted(n, t);
    if (!is_glvalue(n)) {
        /* [class.copy.elision]/1: a prvalue's result object is the
           selected operand's: neither is a temporary of its own */
        bool initializes = at_result_object;
        uint32_t condition = truth(expression(n.a));
        if (initializes)
            result_object = n.b;
        uint32_t second = expression(n.b);
        if (initializes)
            result_object = n.c;
        uint32_t third = expression(n.c);
        return make(cc::AST_NODE_CONDITIONAL, ast_unqualified_type(t),
                    condition, second, third, 0, 0);
    }
    /* the object one of the operands is: its address selected */
    cc::ast_qualified_type pointer = pointer_to(t);
    uint32_t b = object(n.b), c_ = object(n.c);
    if (!b || !c_)
        return 0;
    uint32_t selected =
        make(cc::AST_NODE_CONDITIONAL, pointer, truth(expression(n.a)),
             address_of(b, pointer), address_of(c_, pointer), 0, 0);
    return dereference(selected, t);
}

} // namespace cplusplus::lowering
