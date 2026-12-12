/* operators-and-calls.cpp: operators, assignments, calls and conditionals (lower-internal.h) */
#include <array>
#include "lower-internal.h"
#include "frontend/cplusplus/builtin-registry.h"
#include <math.h>

namespace cplusplus::lowering
{

/* the C token of an operator */
int c_operator(PreprocessingOpOrPunc op)
{
    switch (preprocessing_op_or_punc_primary(op)) {
    case PreprocessingOpOrPunc::Plus:
        return lex::LexTokenPlus;
    case PreprocessingOpOrPunc::Minus:
        return lex::LexTokenMinus;
    case PreprocessingOpOrPunc::Star:
        return lex::LexTokenStar;
    case PreprocessingOpOrPunc::Slash:
        return lex::LexTokenSlash;
    case PreprocessingOpOrPunc::Percent:
        return lex::LexTokenPercent;
    case PreprocessingOpOrPunc::Caret:
        return lex::LexTokenCaret;
    case PreprocessingOpOrPunc::Ampersand:
        return lex::LexTokenAmpersand;
    case PreprocessingOpOrPunc::Bar:
        return lex::LexTokenPipe;
    case PreprocessingOpOrPunc::LessLess:
        return lex::LexTokenLessLess;
    case PreprocessingOpOrPunc::GreaterGreater:
        return lex::LexTokenGreaterGreater;
    case PreprocessingOpOrPunc::EqualEqual:
        return lex::LexTokenEqualEqual;
    case PreprocessingOpOrPunc::ExclamationEqual:
        return lex::LexTokenExclamationEqual;
    case PreprocessingOpOrPunc::Less:
        return lex::LexTokenLess;
    case PreprocessingOpOrPunc::Greater:
        return lex::LexTokenGreater;
    case PreprocessingOpOrPunc::LessEqual:
        return lex::LexTokenLessEqual;
    case PreprocessingOpOrPunc::GreaterEqual:
        return lex::LexTokenGreaterEqual;
    case PreprocessingOpOrPunc::Tilde:
        return lex::LexTokenTilde;
    case PreprocessingOpOrPunc::Exclamation:
        return lex::LexTokenExclamation;
    /* a compound assignment's operator is the binary one */
    case PreprocessingOpOrPunc::PlusEqual:
        return lex::LexTokenPlus;
    case PreprocessingOpOrPunc::MinusEqual:
        return lex::LexTokenMinus;
    case PreprocessingOpOrPunc::StarEqual:
        return lex::LexTokenStar;
    case PreprocessingOpOrPunc::SlashEqual:
        return lex::LexTokenSlash;
    case PreprocessingOpOrPunc::PercentEqual:
        return lex::LexTokenPercent;
    case PreprocessingOpOrPunc::CaretEqual:
        return lex::LexTokenCaret;
    case PreprocessingOpOrPunc::AmpersandEqual:
        return lex::LexTokenAmpersand;
    case PreprocessingOpOrPunc::BarEqual:
        return lex::LexTokenPipe;
    case PreprocessingOpOrPunc::LessLessEqual:
        return lex::LexTokenLessLess;
    case PreprocessingOpOrPunc::GreaterGreaterEqual:
        return lex::LexTokenGreaterGreater;
    default:
        return 0;
    }
}

bool is_comparison(int op)
{
    return op == lex::LexTokenEqualEqual ||
           op == lex::LexTokenExclamationEqual || op == lex::LexTokenLess ||
           op == lex::LexTokenGreater || op == lex::LexTokenLessEqual ||
           op == lex::LexTokenGreaterEqual;
}

/* [ext:gnu_vector_size] v[i]: the lane through a pointer to the first, as
   C's parser does (frontend/c/expression.cpp): the address of a vector
   object, the vector rvalue's bits in a temporary (AST_CAST_VECTOR_ADDRESS) */
uint32_t CLowering::vector_lane(const SemanticNode &n)
{
    auto subscript_node = n.as<SemanticNode::Kind::Subscript>();
    cc::AstQualifiedType vector = type(node(subscript_node.base()).type, n.at);
    cc::AstQualifiedType lane_pointer = pointer_to(type(n.type, n.at));
    uint32_t first = 0;
    if (is_glvalue(node(subscript_node.base()))) {
        uint32_t object_node = object(subscript_node.base());
        if (!object_node)
            return 0;
        first = cast(address_of(object_node, pointer_to(vector)), lane_pointer,
                     cc::AstCastPointerToPointer);
    } else {
        uint32_t value = expression(subscript_node.base());
        if (!value)
            return 0;
        first = cast(value, lane_pointer, cc::AstCastVectorAddress);
    }
    uint32_t index = expression(subscript_node.index());
    if (!first || !index)
        return 0;
    uint8_t flags = 0;
    if (is_glvalue(node(subscript_node.base())))
        flags = cc::AstNodeFlagLvalue;
    /* (the vector's type with the index, as C's parser has it; aux 1: a
       vector of bool, whose lanes are bits) */
    uint16_t bits = 0;
    const struct Type &vt =
        analysis.type_table[node(subscript_node.base()).type.unqualified()];
    const struct Type &lane = analysis.type_table[vt.operand.unqualified()];
    if (lane.kind == Type::Kind::Fundamental &&
        lane.fundamental == FundamentalType::Bool)
        bits = 1;
    return make(cc::AstNodeIndex, type(n.type, n.at), first, to_ptrdiff(index),
                ast_unqualified_type(vector), bits, flags);
}

/*
 * [expr.spaceship]/4-7: p <=> q of arithmetic operands, the category object
 * its member's value is chosen by:
 *     (ta = p, tb = q, (category){ ta < tb ? less : ta == tb ? equivalent
 *                                  : ta > tb ? greater : unordered })
 * the values the program's <compare> gives its categories.
 */
uint32_t CLowering::spaceship(const SemanticNode &n)
{
    auto binary_node = n.as<SemanticNode::Kind::Binary>();
    EntityIndex category = record(n.type).entity;
    Optional<const SemanticAnalysis::OrderingCategory &> known =
        analysis.ordering_category_values(category);
    if (!known || !known->known)
        return fail("a three-way comparison of a category the program's "
                    "<compare> declares in a way not followed",
                    n.at);
    const int8_t *values = known->values;
    const Entity &x = analysis.entity_table[category];
    EntityIndex member = analysis.class_members[x.first_member];
    class_type(category, n.at);
    cc::AstQualifiedType integer = cc::ast_builder_type_basic(cc::AstTypeInt);
    cc::AstQualifiedType t =
        ast_unqualified_type(type(node(binary_node.left()).type, n.at));
    uint32_t p = expression(binary_node.left()),
             q = expression(binary_node.right());
    if (!p || !q)
        return 0;
    uint32_t held_p = full_expression_temporary(t);
    uint32_t held_q = full_expression_temporary(t);
    auto left = [&] { return c_variable(c, held_p, t); };
    auto right = [&] { return c_variable(c, held_q, t); };
    auto compare = [&](PreprocessingOpOrPunc op) {
        return make(cc::AstNodeBinary, integer, left(), right(), 0,
                    static_cast<uint16_t>(c_operator(op)), 0);
    };
    auto constant_int = [&](int64_t v) {
        return cc::ast_builder_integer(c, integer, v);
    };
    uint32_t chosen = constant_int(values[3]);
    chosen = make(cc::AstNodeConditional, integer,
                  compare(PreprocessingOpOrPunc::Greater),
                  constant_int(values[2]), chosen, 0, 0);
    chosen = make(cc::AstNodeConditional, integer,
                  compare(PreprocessingOpOrPunc::EqualEqual),
                  constant_int(values[1]), chosen, 0, 0);
    chosen = make(cc::AstNodeConditional, integer,
                  compare(PreprocessingOpOrPunc::Less), constant_int(values[0]),
                  chosen, 0, 0);
    cc::AstQualifiedType field = type(analysis.entity_table[member].type, n.at);
    chosen = cast(chosen, ast_unqualified_type(field), cc::AstCastInteger);
    OwnedArray<uint32_t> values_list;
    while (values_list.size() < c_fields[member])
        values_list.append(0);
    values_list.append(chosen);
    auto value_count = values_list.size();
    uint32_t initializer =
        make(cc::AstNodeInitializer, type(n.type, n.at), 0,
             cc::ast_builder_list(c, values_list.data(), value_count),
             value_count, 0, 0);
    uint32_t object = compound_literal_of(initializer, type(n.type, n.at));
    uint32_t stored_p = assign(t, left(), p);
    uint32_t stored_q = assign(t, right(), q);
    cc::AstQualifiedType result = type(n.type, n.at);
    return comma(ast_unqualified_type(result), comma(t, stored_p, stored_q),
                 object);
}

uint32_t CLowering::binary(const SemanticNode &n)
{
    auto binary_node = n.as<SemanticNode::Kind::Binary>();
    if (n.operator_token() == PreprocessingOpOrPunc::Spaceship &&
        record(n.type).kind == Type::Kind::ClassType)
        return spaceship(n);
    int op = c_operator(n.operator_token());
    if (!op)
        return fail("a binary operator", n.at);
    /* [conv.ptr]/1: a null pointer value is distinct from every pointer to
       an object or function: the address of a variable or function that is
       not weak compared with one is known, as clang's code generator folds
       it (the variable is then not referenced) */
    if ((op == lex::LexTokenEqualEqual ||
         op == lex::LexTokenExclamationEqual) &&
        ((nonnull_address(binary_node.left()) &&
          null_pointer(binary_node.right())) ||
         (null_pointer(binary_node.left()) &&
          nonnull_address(binary_node.right()))))
        return to_bool(cc::ast_builder_integer(
            c, cc::ast_builder_type_basic(cc::AstTypeInt),
            static_cast<int64_t>(op == lex::LexTokenExclamationEqual)));
    if (record(node(binary_node.left()).type).kind ==
        Type::Kind::PointerToMember)
        return member_pointer_equality(n, op);
    /* [ext:gnu_complex] only the direct lowering to VIR does arithmetic on
       complex values; here it would be an operation on the pair's address */
    if (record(node(binary_node.left()).type).kind == Type::Kind::Complex ||
        record(node(binary_node.right()).type).kind == Type::Kind::Complex) {
        /* (the direct builder may still build the function: it fails in
           direct_declined when it does not) */
        if (cc::ast_builder_options(c)->vir_aid.cxx_vir != 1)
            return fail("arithmetic on a complex value outside the direct "
                        "lowering to VIR",
                        n.at);
        complex_arithmetic_unlowered = true;
        return cc::ast_builder_integer(
            c, cc::ast_builder_type_basic(cc::AstTypeInt), 0);
    }
    uint32_t a = expression(binary_node.left()),
             b = expression(binary_node.right());
    if (!a || !b)
        return 0;
    if (is_comparison(op) && is_vector_kind(record(n.type).kind))
        /* [ext:gnu_vector_size] lane by lane: a signed integer vector */
        return make(cc::AstNodeBinary, type(n.type, n.at), a, b, 0,
                    static_cast<uint16_t>(op), 0);
    if (is_comparison(op))
        return to_bool(make(cc::AstNodeBinary,
                            cc::ast_builder_type_basic(cc::AstTypeInt), a, b, 0,
                            static_cast<uint16_t>(op), 0));
    cc::AstQualifiedType t = ast_unqualified_type(type(n.type, n.at));
    /* [expr.add]/4: a pointer and an integer; C has the pointer first and
       the integer as a ptrdiff_t */
    bool a_pointer =
        record(node(binary_node.left()).type).kind == Type::Kind::Pointer;
    bool b_pointer =
        record(node(binary_node.right()).type).kind == Type::Kind::Pointer;
    if (a_pointer && !b_pointer)
        b = to_ptrdiff(b);
    else if (b_pointer && !a_pointer) {
        uint32_t integer = a;
        a = b;
        b = to_ptrdiff(integer);
    }
    return make(cc::AstNodeBinary, t, a, b, 0, static_cast<uint16_t>(op), 0);
}

/*
 * A trivial assignment of a class whose tail padding a derived class may
 * reuse ([abi:pod]): the left operand may be a base class subobject, so
 * only the class's data size is copied, as clang copies it:
 *     *(p = &a, *(struct { char d[dsize]; } *)p = *(... *)&b, p)
 * with p a temporary.
 */
uint32_t CLowering::data_size_assignment(const SemanticNode &n, uint32_t a,
                                         uint32_t b)
{
    if (!collecting)
        return fail("an assignment of a class with tail padding outside a "
                    "statement",
                    n.at);
    const Entity &x = analysis.entity_table[record(n.type).entity];
    cc::AstQualifiedType t = ast_unqualified_type(type(n.type, n.at));
    cc::AstQualifiedType pointer = pointer_to(t);
    if (!(cc::ast_builder_ast(c)->nodes[b].flags & cc::AstNodeFlagLvalue)) {
        /* [basic.lval]/7: materialize the source before copying its data. */
        uint32_t held = full_expression_temporary(t);
        uint32_t variable = c_variable(c, held, t);
        uint32_t stored = assign(t, variable, b);
        b = dereference(comma(pointer, stored, address_of(variable, pointer)),
                        t);
    }
    cc::AstQualifiedType byte = cc::ast_builder_type_basic(cc::AstTypeChar);
    cc::AstQualifiedType view = cc::ast_builder_type_record(c, "", 0, false);
    cc::AstQualifiedType data =
        cc::ast_builder_type_array(c, byte, x.details().data_size, true);
    const char *field_name = "d";
    size_t field_length = 1;
    uint32_t no_alignment = 0;
    uint8_t not_packed = 0;
    int32_t no_width = -1;
    cc::ast_builder_type_record_complete(c, view, &data, &field_name,
                                         &field_length, &no_alignment,
                                         &not_packed, &no_width, 1);
    cc::AstQualifiedType view_pointer = pointer_to(view);
    uint32_t temporary = c_local(c, pointer);
    temporaries.append(c_declare(c, temporary));
    auto p = [&] { return c_variable(c, temporary, pointer); };
    auto as_view = [&](uint32_t address) {
        return dereference(
            cast(address, view_pointer, cc::AstCastPointerToPointer), view);
    };
    uint32_t stored = assign(pointer, p(), address_of(a, pointer));
    uint32_t copied =
        assign(view, as_view(p()), as_view(address_of(b, pointer)));
    uint32_t sequence = comma(
        pointer, stored, make(cc::AstNodeComma, pointer, copied, p(), 0, 0, 0));
    return dereference(sequence, t);
}

uint32_t CLowering::assignment(const SemanticNode &n)
{
    auto assignment_node = n.as<SemanticNode::Kind::Assignment>();
    uint32_t a = object(assignment_node.left());
    uint32_t b = 0;
    /* (an array is not assignable: its list initializes it) */
    bool initializes = assignment_node.initializes() ||
                       record(n.type).kind == Type::Kind::Array;
    if (a && initializes &&
        node(assignment_node.right()).kind ==
            SemanticNode::Kind::InitializerList &&
        piecewise_initializer(assignment_node.right())) {
        /* [class.base.init]/9: the member built where it is, its
           constructed elements never copied; the value, the object */
        cc::AstQualifiedType t = ast_unqualified_type(type(n.type, n.at));
        uint32_t made =
            initialize_list_into(a, n.type, t, assignment_node.right());
        if (!made)
            return 0;
        cc::AstQualifiedType pointer = pointer_to(t);
        return dereference(comma(pointer, made, address_of(a, pointer)), t);
    }
    const SemanticNode &right = node(assignment_node.right());
    if (a && assignment_node.initializes() &&
        right.kind == SemanticNode::Kind::Conditional &&
        right.as<SemanticNode::Kind::Conditional>().when_true() &&
        !is_glvalue(right) && built_in_place(n.type) && side_effect_free(a)) {
        /* [expr.cond]/7, [dcl.init]/17.6.1: a member initialized from a
           conditional's prvalue of its class is built by the operand chosen
           (LLVM's IntervalMapOverlaps posA(b.empty() ? a.end() : a.find()):
           a copy of the bytes left its SmallVector pointing at a
           temporary's inline storage) */
        cc::AstQualifiedType t = ast_unqualified_type(type(n.type, n.at));
        uint32_t made =
            initialize_list_into(a, n.type, t, assignment_node.right());
        if (!made)
            return 0;
        cc::AstQualifiedType pointer = pointer_to(t);
        return dereference(comma(pointer, made, address_of(a, pointer)), t);
    }
    if (a && assignment_node.initializes() &&
        right.kind == SemanticNode::Kind::Construct &&
        !right.as<SemanticNode::Kind::Construct>().object() &&
        side_effect_free(a)) {
        /* [class.copy.elision]/1, [dcl.init]/17.6.1: a member initialized
           from a prvalue of its class (V8's text_builder_(TextBuilder{...}))
           is that object, its constructor called on the member: a
           temporary copied in as bytes would leave a SmallVector pointing
           at the temporary's inline storage */
        cc::AstQualifiedType t = ast_unqualified_type(type(n.type, n.at));
        uint32_t made = construct_at(right, a, 0, right.at);
        if (!made)
            return 0;
        cc::AstQualifiedType pointer = pointer_to(t);
        return dereference(comma(pointer, made, address_of(a, pointer)), t);
    }
    /* (n.d: a member's store of its initialization, subobject_store: the
       value is the member's, [dcl.init.aggr]/4.2, not a temporary) */
    bool destroyed =
        !assignment_node.initializes() && assignment_node.member_store() != 1 &&
        !is_glvalue(right) &&
        record(right.type).kind == Type::Kind::ClassType &&
        analysis.entity_table[record(right.type).entity].details().destructor &&
        (right.kind == SemanticNode::Kind::InitializerList ||
         right.kind == SemanticNode::Kind::Zero ||
         right.kind == SemanticNode::Kind::Conditional);
    if (destroyed)
        /* [class.temporary]/2, /4: the prvalue a built-in assignment reads
           is a temporary, destroyed at the end of the full-expression (a
           call's and a constructor's are made so where they are lowered) */
        b = temporary_object(assignment_node.right());
    else if (node(assignment_node.right()).kind ==
             SemanticNode::Kind::InitializerList)
        /* [dcl.init.list]/3.4: a member's braced default member
           initializer ([class.base.init]/9.1): its object, copied in */
        b = compound_literal(assignment_node.right());
    else if (assignment_node.initializes())
        /* a member initialized from a prvalue of its class: that object
           ([class.copy.elision]/1, subobject_store) */
        b = initializer(assignment_node.right());
    else
        b = expression(assignment_node.right());
    if (!a || !b)
        return 0;
    cc::AstQualifiedType t = ast_unqualified_type(type(n.type, n.at));
    if (preprocessing_op_or_punc_primary(static_cast<PreprocessingOpOrPunc>(
            n.op)) == PreprocessingOpOrPunc::Equal) {
        const struct Type &r = record(n.type);
        if (empty_object(n.type)) {
            /* [intro.object]/8: an empty class's byte may be another
               member's ([[no_unique_address]]): nothing is stored, whatever
               names the object (libc++'s __hash_function() = std::move(..)
               through a function's reference: a stored byte was the low one
               of the table's size); the right operand, then the left one,
               evaluated ([expr.ass]/1); the assignment's value, the object */
            cc::AstQualifiedType at = pointer_to(t);
            return dereference(comma(at, cast(b, void_type, cc::AstCastVoid),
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
            cc::AstQualifiedType at = pointer_to(t);
            return dereference(comma(at, into, address_of(a, at)), t);
        }
        if (r.kind == Type::Kind::ClassType &&
            analysis.entity_table[r.entity].details().data_size <
                analysis.entity_table[r.entity].details().size)
            return data_size_assignment(n, a, b);
        return assign(t, a, b);
    }
    int op = c_operator(n.operator_token());
    if (!op)
        return fail("an assignment operator", n.at);
    cc::AstQualifiedType computation = 0;
    if (record(node(assignment_node.left()).type).kind == Type::Kind::Pointer) {
        computation = t;
        b = to_ptrdiff(b);
    } else
        computation =
            ast_unqualified_type(type(assignment_node.computation(), n.at));
    return make(cc::AstNodeAssign, t, a, b, computation,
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
uint32_t CLowering::stdc_bits(const SemanticNode &n, cc::AstQualifiedType t,
                              uint32_t argument)
{
    SemanticIndex callee = n.as<SemanticNode::Kind::Call>().callee();
    if (node(callee).kind == SemanticNode::Kind::Conversion)
        callee = node(callee).as<SemanticNode::Kind::Conversion>().operand();
    const GnuBuiltin &row =
        gnu_builtin_at(analysis.entity_table[node(callee).entity_a()]
                           .details()
                           .gnu_builtin_row);
    cc::AstQualifiedType x_type = ast_unqualified_type(type_of(argument));
    uint64_t bytes = cc::ast_builder_type_size(c, x_type);
    if (bytes > 8)
        return fail("a C23 bit function (__builtin_stdc_*, "
                    "__builtin_bitreverseg) of a 128-bit integer outside a "
                    "constant expression",
                    n.at);
    auto width = static_cast<int64_t>(bytes * 8);
    cc::AstQualifiedType integer = cc::ast_builder_type_basic(cc::AstTypeInt);
    cc::AstQualifiedType wide =
        cc::ast_builder_type_basic(cc::AstTypeUnsignedLongLong);
    uint32_t held = full_expression_temporary(x_type);
    uint32_t stored = assign(x_type, c_variable(c, held, x_type), argument);
    auto x = [&] { return c_variable(c, held, x_type); };
    auto binary = [&](uint32_t l, uint32_t r, int op, cc::AstQualifiedType u) {
        return make(cc::AstNodeBinary, u, l, r, 0, static_cast<uint16_t>(op),
                    0);
    };
    auto number = [&](cc::AstQualifiedType u, int64_t value) {
        return cc::ast_builder_integer(c, u, value);
    };
    /* ~x and x - 1 of x's type */
    auto inverse = [&] {
        return cast(binary(cast(x(), wide, cc::AstCastInteger),
                           number(wide, -1), lex::LexTokenCaret, wide),
                    x_type, cc::AstCastInteger);
    };
    auto count = [&](const char *name, uint32_t value, int64_t fallback) {
        std::array<uint32_t, 2> operands = {value, number(integer, fallback)};
        return cc::ast_builder_builtin_call(c, name, strlen(name), integer,
                                            operands.data(), 2);
    };
    auto plus_one = [&](uint32_t value) {
        return binary(value, number(integer, 1), lex::LexTokenPlus, integer);
    };
    auto power = [&](uint32_t shift) {
        return binary(number(wide, 1), shift, lex::LexTokenLessLess, wide);
    };
    uint32_t r = 0;
    switch (static_cast<BuiltinStdcOp>(row.which)) {
    case BuiltinStdcOp::LeadingZeros:
        r = count("__builtin_clzg", x(), width);
        break;
    case BuiltinStdcOp::LeadingOnes:
        r = count("__builtin_clzg", inverse(), width);
        break;
    case BuiltinStdcOp::TrailingOnes:
        r = count("__builtin_ctzg", inverse(), width);
        break;
    case BuiltinStdcOp::FirstLeadingZero:
        r = plus_one(count("__builtin_clzg", inverse(), -1));
        break;
    case BuiltinStdcOp::FirstLeadingOne:
        r = plus_one(count("__builtin_clzg", x(), -1));
        break;
    case BuiltinStdcOp::FirstTrailingZero:
        r = plus_one(count("__builtin_ctzg", inverse(), -1));
        break;
    case BuiltinStdcOp::FirstTrailingOne:
        r = plus_one(count("__builtin_ctzg", x(), -1));
        break;
    case BuiltinStdcOp::CountZeros: {
        uint32_t ones = x();
        ones = cc::ast_builder_builtin_call(c, "__builtin_popcountg", 19,
                                            integer, &ones, 1);
        r = binary(number(integer, width), ones, lex::LexTokenMinus, integer);
        break;
    }
    case BuiltinStdcOp::BitWidth:
        r = binary(number(integer, width), count("__builtin_clzg", x(), width),
                   lex::LexTokenMinus, integer);
        break;
    case BuiltinStdcOp::HasSingleBit: {
        uint32_t ones = x();
        ones = cc::ast_builder_builtin_call(c, "__builtin_popcountg", 19,
                                            integer, &ones, 1);
        r = to_bool(
            binary(ones, number(integer, 1), lex::LexTokenEqualEqual, integer));
        return comma(t, stored, r);
    }
    case BuiltinStdcOp::BitFloor: {
        uint32_t shift =
            binary(number(integer, width - 1), count("__builtin_clzg", x(), 0),
                   lex::LexTokenMinus, integer);
        uint32_t zero =
            binary(x(), number(x_type, 0), lex::LexTokenEqualEqual, integer);
        r = make(cc::AstNodeConditional, wide, zero, number(wide, 0),
                 power(shift), 0, 0);
        break;
    }
    case BuiltinStdcOp::BitCeil: {
        auto shift = [&] {
            uint32_t less =
                cast(binary(cast(x(), wide, cc::AstCastInteger),
                            number(wide, 1), lex::LexTokenMinus, wide),
                     x_type, cc::AstCastInteger);
            return binary(number(integer, width),
                          count("__builtin_clzg", less, 0), lex::LexTokenMinus,
                          integer);
        };
        uint32_t fits =
            binary(shift(), number(integer, width), lex::LexTokenLess, integer);
        uint32_t above = make(cc::AstNodeConditional, wide, fits,
                              power(shift()), number(wide, 0), 0, 0);
        uint32_t small =
            binary(cast(x(), wide, cc::AstCastInteger), number(wide, 1),
                   lex::LexTokenLessEqual, integer);
        r = make(cc::AstNodeConditional, wide, small, number(wide, 1), above, 0,
                 0);
        break;
    }
    case BuiltinStdcOp::Bitreverse: {
        if (bytes == 1 &&
            record(
                node(analysis.semantics.nodes(
                         n.as<SemanticNode::Kind::Call>().arguments_first())[0])
                    .type)
                    .fundamental == FundamentalType::Bool) {
            r = x();
            break;
        }
        const char *name = "__builtin_bitreverse8";
        cc::AstQualifiedType u =
            cc::ast_builder_type_basic(cc::AstTypeUnsignedChar);
        if (bytes == 2) {
            name = "__builtin_bitreverse16";
            u = cc::ast_builder_type_basic(cc::AstTypeUnsignedShort);
        } else if (bytes == 4) {
            name = "__builtin_bitreverse32";
            u = cc::ast_builder_type_basic(cc::AstTypeUnsignedInt);
        } else if (bytes == 8) {
            name = "__builtin_bitreverse64";
            u = wide;
        }
        uint32_t value = cast(x(), u, cc::AstCastInteger);
        r = cc::ast_builder_builtin_call(c, name, strlen(name), u, &value, 1);
        break;
    }
    default:
        return fail("a C23 bit function of this front end", n.at);
    }
    if (!r)
        return fail("a C23 bit function the C front end has no builtin for",
                    n.at);
    r = cast(r, t, cc::AstCastInteger);
    return comma(t, stored, r);
}

/* [ext:gnu_library_builtins] a call of a function of C language linkage with
   no definition that names an x86-64 instruction (_mm_pause, __rdtsc, ...) */
uint32_t CLowering::x86_header_call(SemanticIndex function,
                                    const OwnedArray<uint32_t> &arguments)
{
    if (node(function).kind == SemanticNode::Kind::Conversion &&
        static_cast<ConversionKind>(node(function).op) ==
            ConversionKind::FunctionToPointer)
        function =
            node(function).as<SemanticNode::Kind::Conversion>().operand();
    if (node(function).kind != SemanticNode::Kind::Entity)
        return 0;
    const Entity &f = analysis.entity_table[node(function).entity_a()];
    if (f.kind != Entity::Kind::Function || !f.c_language_linkage ||
        f.defined || !f.name)
        return 0;
    size_t length = 0;
    const char *name = tokens.pp.identifier_spelling(f.name - 1, &length);
    return cc::ast_builder_x86_header_call(c, name, length, arguments.data(),
                                           arguments.size());
}

/* [ext:gnu_library_builtins] the name of the library function the callee is:
   the C library's (C language linkage) or a __builtin_ one,
   without the prefix; null if it is neither */
const char *CLowering::library_name(SemanticIndex function, size_t &length,
                                    bool &builtin)
{
    if (node(function).kind == SemanticNode::Kind::Conversion &&
        static_cast<ConversionKind>(node(function).op) ==
            ConversionKind::FunctionToPointer)
        function =
            node(function).as<SemanticNode::Kind::Conversion>().operand();
    if (node(function).kind != SemanticNode::Kind::Entity)
        return "";
    const Entity &f = analysis.entity_table[node(function).entity_a()];
    if (f.kind != Entity::Kind::Function || !f.name)
        return "";
    const char *name = tokens.pp.identifier_spelling(f.name - 1, &length);
    /* (a standard name defined here too, as clang; but its own sqrt) */
    if (f.defined && length >= 4 && !memcmp(name, "sqrt", 4))
        return "";
    builtin = length > 10 && !memcmp(name, "__builtin_", 10);
    if (builtin) {
        name += 10;
        length -= 10;
    } else if (!f.c_language_linkage) {
        return "";
    }
    return name;
}

uint32_t CLowering::abs_call(SemanticIndex function,
                             const OwnedArray<uint32_t> &arguments)
{
    size_t length = 0;
    bool builtin = false;
    const char *name = library_name(function, length, builtin);
    if (!*name || arguments.size() != 1)
        return 0;
    return cc::ast_builder_abs_call(c, name, length, arguments[0], builtin);
}

uint32_t CLowering::forwarded_call(SemanticIndex function,
                                   cc::AstQualifiedType result,
                                   const OwnedArray<uint32_t> &arguments)
{
    size_t length = 0;
    bool builtin = false;
    const char *name = library_name(function, length, builtin);
    if (!*name || builtin)
        return 0;
    return cc::ast_builder_library_forward(c, name, length, result,
                                           arguments.data(), arguments.size());
}

uint32_t CLowering::math_call(SemanticIndex function, uint32_t call)
{
    size_t length = 0;
    bool builtin = false;
    const char *name = library_name(function, length, builtin);
    if (!*name)
        return 0;
    return cc::ast_builder_math_call(c, name, length, call, builtin);
}

uint32_t CLowering::special_builtin(BuiltinLowering lowering,
                                    const SemanticNode &n,
                                    cc::AstQualifiedType t,
                                    const OwnedArray<uint32_t> &arguments)
{
    auto count = arguments.size();
    switch (lowering) {
    case BuiltinLowering::Identity:
        return arguments[0];
    case BuiltinLowering::Discard: {
        uint32_t all = 0;
        for (uint32_t i = 0; i < count; i++) {
            uint32_t one = cast(arguments[i], void_type, cc::AstCastVoid);
            if (all)
                all = comma(void_type, all, one);
            else
                all = one;
        }
        if (!all)
            all = cast(cc::ast_builder_integer(
                           c, cc::ast_builder_type_basic(cc::AstTypeInt), 0),
                       void_type, cc::AstCastVoid);
        return all;
    }
    case BuiltinLowering::Trap:
        return cc::ast_builder_builtin_call(c, "__builtin_trap", 14, t);
    case BuiltinLowering::Bswap: {
        /* the argument as the unsigned integer of its width, swapped, and
           the result as the argument's type */
        uint64_t bytes = cc::ast_builder_type_size(c, type_of(arguments[0]));
        if (bytes == 1)
            return arguments[0];
        const char *name = "__builtin_bswap16";
        cc::AstQualifiedType u =
            cc::ast_builder_type_basic(cc::AstTypeUnsignedShort);
        if (bytes == 4) {
            name = "__builtin_bswap32";
            u = cc::ast_builder_type_basic(cc::AstTypeUnsignedInt);
        } else if (bytes == 8) {
            name = "__builtin_bswap64";
            u = cc::ast_builder_type_basic(cc::AstTypeUnsignedLongLong);
        }
        uint32_t x = cast(arguments[0], u, cc::AstCastInteger);
        uint32_t swapped =
            cc::ast_builder_builtin_call(c, name, strlen(name), u, &x, 1);
        return cast(swapped, t, cc::AstCastInteger);
    }
    case BuiltinLowering::ClearPadding: {
        /* [ext:clang_builtin_functions] zero every byte of the pointee object
           that no base or non-static data member occupies */
        if (!n.as<SemanticNode::Kind::Call>().arguments_count())
            return cast(cc::ast_builder_integer(
                            c, cc::ast_builder_type_basic(cc::AstTypeInt), 0),
                        void_type, cc::AstCastVoid);
        SemanticIndex arg_node = analysis.semantics.nodes(
            n.as<SemanticNode::Kind::Call>().arguments_first())[0];
        QualifiedType ptr_type = node(arg_node).type;
        QualifiedType pointee = record(ptr_type).operand;
        uint64_t total = cc::ast_builder_type_size(c, type(pointee, n.at));
        if (!total || (record(pointee).kind != Type::Kind::ClassType &&
                       record(pointee).kind != Type::Kind::Array))
            return cast(arguments[0], void_type, cc::AstCastVoid);
        OwnedArray<uint8_t> covered;
        covered.resize(static_cast<size_t>(total));
        for (size_t i = 0; i < covered.size(); i++)
            covered[i] = 0;
        bool virtual_bases = false;
        auto mark_type = [&](auto &&self, QualifiedType qt,
                             uint64_t base_off) -> void {
            const struct Type &rt = record(qt);
            if (rt.kind == Type::Kind::Array && rt.bound_known) {
                uint64_t elem_size =
                    cc::ast_builder_type_size(c, type(rt.operand, n.at));
                for (uint64_t i = 0; i < rt.bound; i++)
                    self(self, rt.operand, base_off + i * elem_size);
                return;
            }
            if (rt.kind == Type::Kind::ClassType) {
                EntityIndex ce = rt.entity;
                const Entity &cx = analysis.entity_table[ce];
                virtual_bases |= cx.details().virtual_base_count != 0;
                /* [abi:vtable]: a dynamic class's first word is its
                   virtual table pointer */
                if (analysis.polymorphic_class(ce))
                    for (uint64_t b = 0; b < 8 && base_off + b < total; b++)
                        covered[static_cast<size_t>(base_off + b)] = 0xff;
                for (EntityIndex base_index : analysis.bases_of(cx)) {
                    const Entity &b = analysis.entity_table[base_index];
                    if (!b.virtual_base)
                        self(self, b.type, base_off + b.details().offset);
                }
                for (EntityIndex me : analysis.members_of(cx)) {
                    const Entity &mx = analysis.entity_table[me];
                    if (mx.bit_field) {
                        /* (an unnamed one is padding) */
                        uint64_t first = base_off * 8 + mx.details().bit_offset;
                        for (uint64_t at = first;
                             mx.name && at < first + mx.details().bit_width &&
                             at / 8 < total;
                             at++) {
                            auto byte = static_cast<size_t>(at / 8);
                            covered[byte] = static_cast<uint8_t>(covered[byte] |
                                                                 1U << at % 8);
                        }
                    } else {
                        self(self, mx.type, base_off + mx.details().offset);
                    }
                }
                return;
            }
            uint64_t sz = cc::ast_builder_type_size(c, type(qt, n.at));
            for (uint64_t b = 0; b < sz && base_off + b < total; b++)
                covered[static_cast<size_t>(base_off + b)] = 0xff;
        };
        mark_type(mark_type, pointee, 0);
        if (virtual_bases)
            return fail("the padding of a class with virtual bases", n.at);
        cc::AstQualifiedType u8 =
            cc::ast_builder_type_basic(cc::AstTypeUnsignedChar);
        cc::AstQualifiedType u8p = pointer_to(u8);
        cc::AstQualifiedType sz_t = cc::ast_builder_type_basic(cc::AstTypeLong);
        uint32_t base_ptr =
            cast(arguments[0], u8p, cc::AstCastPointerToPointer);
        uint32_t tmp = c_local(c, u8p);
        OwnedArray<uint32_t> stmts;
        stmts.append(c_declare(c, tmp));
        stmts.append(
            c_statement(c, assign(u8p, c_variable(c, tmp, u8p), base_ptr)));
        uint32_t zero = cc::ast_builder_integer(c, u8, 0);
        for (uint64_t off = 0; off < total; off++) {
            uint8_t held = covered[static_cast<size_t>(off)];
            if (held == 0xff)
                continue;
            uint32_t ptr = c_variable(c, tmp, u8p);
            if (off)
                ptr = make(
                    cc::AstNodeBinary, u8p, ptr,
                    cc::ast_builder_integer(c, sz_t, static_cast<int64_t>(off)),
                    0, lex::LexTokenPlus, 0);
            uint32_t made = zero;
            if (held) {
                cc::AstQualifiedType word =
                    cc::ast_builder_type_basic(cc::AstTypeInt);
                uint32_t again = c_variable(c, tmp, u8p);
                if (off)
                    again = make(cc::AstNodeBinary, u8p, again,
                                 cc::ast_builder_integer(
                                     c, sz_t, static_cast<int64_t>(off)),
                                 0, lex::LexTokenPlus, 0);
                made =
                    make(cc::AstNodeBinary, word,
                         cast(dereference(again, u8), word, cc::AstCastInteger),
                         cc::ast_builder_integer(c, word, held), 0,
                         lex::LexTokenAmpersand, 0);
                made = cast(made, u8, cc::AstCastInteger);
            }
            stmts.append(
                c_statement(c, assign(u8, dereference(ptr, u8), made)));
        }
        return statement_expression(void_type, block(stmts));
    }
    case BuiltinLowering::Refuse:
        return fail("__builtin_is_within_lifetime outside a constant "
                    "expression",
                    n.at);
    case BuiltinLowering::StdcBits:
        return stdc_bits(n, t, arguments[0]);
    case BuiltinLowering::VtablePointer: {
        /* the virtual table pointer is the first word of the object
           ([abi:vtable]): loaded through a pointer to a const void * */
        cc::AstQualifiedType word = t;
        uint32_t slot =
            cast(arguments[0], pointer_to(word), cc::AstCastPointerToPointer);
        return dereference(slot, word);
    }
    case BuiltinLowering::Align: {
        /* [ext:clang_builtin_functions] an integer or pointer operand and
           an alignment a (held when it is no constant): in unsigned long
           long, (x + (a - 1)) & ~(a - 1), x & ~(a - 1), or
           (x & (a - 1)) == 0, converted back (a pointer: from its address) */
        SemanticIndex callee = n.as<SemanticNode::Kind::Call>().callee();
        if (node(callee).kind == SemanticNode::Kind::Conversion)
            callee =
                node(callee).as<SemanticNode::Kind::Conversion>().operand();
        const GnuBuiltin &row =
            gnu_builtin_at(analysis.entity_table[node(callee).entity_a()]
                               .details()
                               .gnu_builtin_row);
        NodeList items = analysis.semantics.nodes(
            n.as<SemanticNode::Kind::Call>().arguments_first());
        bool pointer = record(node(items[0]).type).kind == Type::Kind::Pointer;
        SemanticIndex alignment = items[1];
        while (node(alignment).kind == SemanticNode::Kind::Conversion)
            alignment =
                node(alignment).as<SemanticNode::Kind::Conversion>().operand();
        cc::AstQualifiedType wide =
            cc::ast_builder_type_basic(cc::AstTypeUnsignedLongLong);
        cc::AstQualifiedType narrow =
            cc::ast_builder_type_basic(cc::AstTypeInt);
        auto binary = [&](uint32_t l, uint32_t r, int op,
                          cc::AstQualifiedType type_) {
            return make(cc::AstNodeBinary, type_, l, r, 0,
                        static_cast<uint16_t>(op), 0);
        };
        /* a - 1 and ~(a - 1) */
        uint32_t stored = 0;
        uint32_t held = 0;
        uint64_t av = node(alignment).value;
        bool constant = node(alignment).kind == SemanticNode::Kind::Constant;
        uint32_t x = arguments[0];
        if (pointer)
            x = cast(x, wide, cc::AstCastPointerToInteger);
        else
            x = cast(x, wide, cc::AstCastInteger);
        if (!constant) {
            /* (the operand first, as the arguments are evaluated) */
            uint32_t operand = full_expression_temporary(wide);
            held = full_expression_temporary(wide);
            stored =
                comma(wide, assign(wide, c_variable(c, operand, wide), x),
                      assign(wide, c_variable(c, held, wide),
                             cast(arguments[1], wide, cc::AstCastInteger)));
            x = c_variable(c, operand, wide);
        }
        auto low = [&] {
            if (constant)
                return cc::ast_builder_integer(c, wide,
                                               static_cast<int64_t>(av - 1));
            return binary(c_variable(c, held, wide),
                          cc::ast_builder_integer(c, wide, 1),
                          lex::LexTokenMinus, wide);
        };
        auto high = [&] {
            return binary(low(), cc::ast_builder_integer(c, wide, -1),
                          lex::LexTokenCaret, wide);
        };
        uint32_t r = 0;
        if (row.which == 2) {
            uint32_t rest = binary(x, low(), lex::LexTokenAmpersand, wide);
            r = to_bool(binary(rest, cc::ast_builder_integer(c, wide, 0),
                               lex::LexTokenEqualEqual, narrow));
        } else {
            if (row.which == 0)
                x = binary(x, low(), lex::LexTokenPlus, wide);
            x = binary(x, high(), lex::LexTokenAmpersand, wide);
            if (pointer)
                r = cast(x, t, cc::AstCastIntegerToPointer);
            else
                r = cast(x, t, cc::AstCastInteger);
        }
        if (stored)
            return comma(t, stored, r);
        return r;
    }
    case BuiltinLowering::Node:
        break;
    }
    return fail("a builtin of this front end", 0);
}

bool CLowering::unevaluated_temporaries(const SemanticNode &n)
{
    SemanticIndex callee = n.as<SemanticNode::Kind::Call>().callee();
    if (node(callee).kind == SemanticNode::Kind::Conversion)
        callee = node(callee).as<SemanticNode::Kind::Conversion>().operand();
    if (n.as<SemanticNode::Kind::Call>().arguments_count() != 1 ||
        node(callee).kind != SemanticNode::Kind::Entity)
        return false;
    uint16_t row =
        analysis
            .entity_table
                [node(callee).as<SemanticNode::Kind::Entity>().entity()]
            .details()
            .gnu_builtin_row;
    if (!row || gnu_builtin_at(row).fold != BuiltinFold::ConstantP)
        return false;
    /* (lowered to see what it would make, then forgotten) */
    size_t first = temporaries.size();
    size_t first_destruction = destructions.size();
    uint32_t operand = expression(analysis.semantics.nodes(
        n.as<SemanticNode::Kind::Call>().arguments_first())[0]);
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
uint32_t CLowering::trivial_assignment_call(const SemanticNode &n)
{
    if (!collecting)
        return fail("a call of a trivial assignment operator outside a "
                    "statement",
                    n.at);
    uint32_t object = expression(n.as<SemanticNode::Kind::Call>().object());
    if (!object)
        return 0;
    uint32_t source = expression(analysis.semantics.nodes(
        n.as<SemanticNode::Kind::Call>().arguments_first())[0]);
    if (!source)
        return 0;
    cc::AstQualifiedType t = ast_unqualified_type(type(n.type, n.at));
    cc::AstQualifiedType pointer = pointer_to(t);
    uint32_t right_first = 0;
    if (n.as<SemanticNode::Kind::Call>().right_first() &&
        !side_effect_free(source)) {
        /* [expr.ass]/1: an operator's right operand before its left */
        cc::AstQualifiedType st = type_of(source);
        uint32_t from = c_local(c, st);
        temporaries.append(c_declare(c, from));
        right_first = assign(st, c_variable(c, from, st), source);
        source = c_variable(c, from, st);
    }
    uint32_t held = c_local(c, pointer);
    temporaries.append(c_declare(c, held));
    auto p = [&] { return c_variable(c, held, pointer); };
    uint32_t stored = assign(
        pointer, p(), cast(object, pointer, cc::AstCastPointerToPointer));
    if (right_first)
        stored = comma(pointer, right_first, stored);
    uint32_t from =
        dereference(cast(source, pointer, cc::AstCastPointerToPointer), t);
    const Entity &x = analysis.entity_table[record(n.type).entity];
    uint32_t copied = 0;
    if (empty_object(n.type))
        /* nothing is stored */
        copied = cast(address_of(from, pointer), void_type, cc::AstCastVoid);
    else if (x.details().data_size < x.details().size)
        copied = data_size_assignment(n, dereference(p(), t), from);
    else
        copied = assign(t, dereference(p(), t), from);
    if (!copied)
        return 0;
    uint32_t then = make(cc::AstNodeComma, pointer, copied, p(), 0, 0, 0);
    return dereference(comma(pointer, stored, then), t);
}

uint32_t CLowering::call(const SemanticNode &n)
{
    auto call_node = n.as<SemanticNode::Kind::Call>();
    /* [ext:gnu_library_builtins] __builtin_constant_p's operand is not
       evaluated: one that would make temporaries with destructors (Catch's
       CHECK) answers false, nothing of it lowered into the program */
    if (unevaluated_temporaries(n))
        return cc::ast_builder_integer(
            c, cc::ast_builder_type_basic(cc::AstTypeInt), 0);
    QualifiedType function_type = node(call_node.callee()).type;
    if (call_node.object() && !call_node.virtual_call() &&
        call_node.arguments_count() == 1 &&
        node(call_node.callee()).kind == SemanticNode::Kind::Entity &&
        analysis.entity_table[node(call_node.callee()).entity_a()]
            .trivial_assignment)
        return trivial_assignment_call(n);
    uint32_t callee = 0;
    uint32_t builtin = 0;
    bool untyped_builtin = false;
    BuiltinLowering lowering = BuiltinLowering::Node;
    OwnedArray<uint32_t> arguments;
    /* a call through a pointer to member function: its statements
       first ([expr.mptr.oper]/6) */
    OwnedArray<uint32_t> through;
    uint32_t before_call = 0;
    bool member_pointer_call = node(call_node.callee()).kind ==
                               SemanticNode::Kind::MemberPointerAccess;
    /* a result built where it is used ([class.copy.elision]/1) comes
       from the call itself, no statement expression's copy of it: the
       values held for the call are then temporaries of the
       full-expression, assigned by comma operands */
    bool in_place = false;
    /* the function named, called without virtual dispatch */
    EntityIndex direct_callee = {};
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
    } else if (call_node.virtual_call()) {
        /* [class.virtual]/16: the final overrider, the function pointer in
           the object's virtual table at the function's slot
           ([abi:vtable-components]); the object's address is read twice,
           so it is lowered twice when that has no effect, else held */
        Reread r;
        uint32_t first = read_first(call_node.object(), r,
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
        callee =
            virtual_function(node(call_node.callee()).entity_a(), again, n.at);
        if (!callee)
            return 0;
        arguments.append(object);
    } else {
        /* [ext:gnu_library_builtins] __builtin_is_constant_evaluated()
           evaluated at run time: false ([meta.const.eval]/1) */
        SemanticIndex named = call_node.callee();
        if (node(named).kind == SemanticNode::Kind::Conversion &&
            static_cast<ConversionKind>(node(named).op) ==
                ConversionKind::FunctionToPointer)
            named = node(named).as<SemanticNode::Kind::Conversion>().operand();
        if (node(named).kind == SemanticNode::Kind::Entity &&
            (analysis.entity_table[node(named).entity_a()].gnu_flags &
             GnuFlag::IsConstantEvaluated))
            return cc::ast_builder_integer(
                c,
                ast_unqualified_type(type(record(function_type).operand, n.at)),
                0);
        if (node(named).kind == SemanticNode::Kind::Entity &&
            (analysis.entity_table[node(named).entity_a()].gnu_flags &
             GnuFlag::CoroutineBuiltin)) {
            NodeList items =
                analysis.semantics.nodes(call_node.arguments_first());
            uint32_t seq = 0;
            uint32_t first_arg = 0;
            for (uint32_t i = 0; i < call_node.arguments_count(); i++) {
                uint32_t a = expression(items[i]);
                if (!a)
                    return 0;
                if (i == 0)
                    first_arg = a;
                if (seq)
                    seq = make(cc::AstNodeComma, type_of(a), seq, a, 0, 0, 0);
                else
                    seq = a;
            }
            cc::AstQualifiedType rtype =
                ast_unqualified_type(type(n.type, n.at));
            const struct Type &rt = analysis.type_table[n.type.unqualified()];
            if (rt.kind == Type::Kind::Fundamental &&
                rt.fundamental == FundamentalType::Void) {
                if (seq)
                    return cast(seq, rtype, cc::AstCastVoid);
                return cast(
                    cc::ast_builder_integer(
                        c, cc::ast_builder_type_basic(cc::AstTypeInt), 0),
                    rtype, cc::AstCastVoid);
            }
            uint32_t result = 0;
            if (call_node.arguments_count() == 0 &&
                rt.kind == Type::Kind::Pointer) {
                result = noop_coroutine_handle(rtype);
            } else if (call_node.arguments_count() == 3 && first_arg) {
                result = first_arg;
            } else {
                int ck = cc::AstCastInteger;
                if (rt.kind == Type::Kind::Pointer)
                    ck = cc::AstCastIntegerToPointer;
                result =
                    cast(cc::ast_builder_integer(
                             c, cc::ast_builder_type_basic(cc::AstTypeInt), 0),
                         rtype, ck);
            }
            if (seq && result != first_arg)
                return make(cc::AstNodeComma, rtype, seq, result, 0, 0, 0);
            return result;
        }
        /* [impl.clang] std::move, std::forward, std::addressof and the
           other library builtins: the argument's object, no function call
           emitted (the definition is not instantiated) */
        if (node(named).kind == SemanticNode::Kind::Entity &&
            call_node.arguments_count() == 1 &&
            analysis.cxx_library_builtin(node(named).entity_a())) {
            NodeList items =
                analysis.semantics.nodes(call_node.arguments_first());
            uint32_t arg = expression(items[0]);
            if (!arg)
                return 0;
            cc::AstQualifiedType rtype = type(n.type, n.at);
            cc::AstQualifiedType want = pointer_to(rtype);
            /* (addressof: the address is the value) */
            if (n.category == ValueCategory::Prvalue)
                want = rtype;
            if (type_of(arg) != want)
                arg = cast(arg, want, cc::AstCastPointerToPointer);
            if (n.category == ValueCategory::Prvalue)
                return arg;
            return dereference(arg, rtype);
        }
        /* [impl.clang] constant-fold __builtin_sqrt / __builtin_ceill on
           floating-point literals (no libm call emitted).  Only the
           builtins themselves: a program's own sqrt (in any namespace, or
           the library's ::sqrt) is another entity and is called. */
        if (node(named).kind == SemanticNode::Kind::Entity &&
            call_node.arguments_count() == 1 &&
            (analysis.entity_table[node(named).entity_a()].gnu_flags &
             GnuFlag::LibraryFunction)) {
            OwnedBuffer fn_name;
            spelling(node(named).entity_a(), fn_name);
            NodeList items =
                analysis.semantics.nodes(call_node.arguments_first());
            const SemanticNode &a0 = node(items[0]);
            if (a0.kind == SemanticNode::Kind::Constant &&
                record(a0.type).kind == Type::Kind::Fundamental &&
                (record(a0.type).fundamental == FundamentalType::Double ||
                 record(a0.type).fundamental == FundamentalType::LongDouble)) {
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
                    OwnedBuffer lit;
                    analysis.token_spelling(a0.at, lit.get());
                    if (lit.size()) {
                        common::buffer_append(lit.get(), "", 1);
                        char *end = lit.get()->p;
                        long double v = strtold(lit.data(), &end);
                        if (is_sqrt && v >= 0.0L)
                            v = sqrtl(v);
                        else if (is_ceill)
                            v = ceill(v);
                        else
                            is_sqrt = false;
                        if (is_sqrt || is_ceill) {
                            OwnedBuffer out;
                            common::buffer_format_append(out.get(), "%.21Lg",
                                                         v);
                            return cc::ast_builder_floating_literal(
                                c, type(n.type, n.at), out.data(), out.size());
                        }
                    }
                }
            }
        }
        if (node(named).kind == SemanticNode::Kind::Entity &&
            (analysis.entity_table[node(named).entity_a()].gnu_flags &
             GnuFlag::CompilerBuiltin))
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
            SemanticIndex function = call_node.callee();
            if (node(named).kind == SemanticNode::Kind::Entity)
                direct_callee = node(named).entity_a();
            if (node(named).kind == SemanticNode::Kind::Comma) {
                before_call =
                    discard(node(named).as<SemanticNode::Kind::Comma>().left());
                if (!before_call)
                    return 0;
                function = node(named).as<SemanticNode::Kind::Comma>().right();
                function_type = node(function).type;
            }
            callee = expression(function);
            if (!callee)
                return 0;
            if (record(function_type).kind == Type::Kind::Pointer)
                function_type = record(function_type).operand;
            else
                callee = cast(callee, pointer_to(type_of(callee)),
                              cc::AstCastFunctionDecay);
        }
        if (call_node.object()) {
            /* the implicit object argument: the object's address, the
               function's first parameter */
            uint32_t object = expression(call_node.object());
            if (!object)
                return 0;
            arguments.append(object);
        }
    }
    NodeList items = analysis.semantics.nodes(call_node.arguments_first());
    const struct Type &ft = record(function_type);
    CheckedSpan<const QualifiedType> parameters =
        analysis.type_table.parameters(function_type.unqualified());
    size_t guarded = handed_guards.size();
    for (uint32_t i = 0; i < call_node.arguments_count(); i++) {
        uint32_t a = 0;
        const SemanticNode &item = node(items[i]);
        if (item.kind == SemanticNode::Kind::Entity && item.op) {
            /* a closure's __invoke: the address its caller passed */
            a = handed_on_argument(item, parameters[i], n.at);
        } else if (i < ft.parameter_count && collecting &&
                   nontrivial_object(parameters[i]))
            a = class_argument(items[i], parameters[i], n.at);
        else if (i < ft.parameter_count && passed_indirectly(parameters[i]))
            a = indirect_argument(items[i], parameters[i], n.at);
        else if (node(items[i]).kind == SemanticNode::Kind::InitializerList)
            /* a class's object initialized by a braced-init-list
               ([dcl.init.list]/3.4): its value */
            a = compound_literal(items[i]);
        else if (builtin && node(items[i]).evaluation == Constness::Constant &&
                 record(node(items[i]).type).kind == Type::Kind::Fundamental &&
                 record(node(items[i]).type).fundamental ==
                     FundamentalType::Int)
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
    if (call_node.right_first() && arguments.size() == 2 && collecting &&
        call_node.arguments_count() &&
        call_node.arguments_count() <= ft.parameter_count &&
        record(parameters[call_node.arguments_count() - 1]).kind !=
            Type::Kind::ClassType &&
        !side_effect_free(arguments[1])) {
        /* [expr.ass]/1, [over.match.oper]/2: an assignment operator's right
           operand, held, is evaluated before its left: C leaves a call's
           arguments unsequenced (LLVM's Map[I] = calculate(...): the
           reference to the element taken before the call grew the map) */
        cc::AstQualifiedType st = type_of(arguments[1]);
        uint32_t from = c_local(c, st);
        temporaries.append(c_declare(c, from));
        uint32_t first = assign(st, c_variable(c, from, st), arguments[1]);
        /* (a virtual one reads the object for its callee too, perhaps
           from the temporary that before_call sets) */
        if (!call_node.virtual_call())
            arguments[0] = comma(type_of(arguments[0]), first, arguments[0]);
        else if (before_call)
            before_call = comma(type_of(before_call), first, before_call);
        else
            before_call = first;
        arguments[1] = c_variable(c, from, st);
    }
    QualifiedType result = record(function_type).operand;
    /* an atomic builtin's type is by its arguments: the call's */
    if (untyped_builtin)
        result = n.type;
    cc::AstQualifiedType t = ast_unqualified_type(type(result, n.at));
    uint32_t handed = hand_over_arguments(guarded, arguments, callee);
    auto count = arguments.size();
    uint32_t made = 0;
    if (builtin && lowering != BuiltinLowering::Node) {
        made = special_builtin(lowering, n, t, arguments);
        if (!made)
            return 0;
    } else if (builtin) {
        size_t length = 0;
        const char *spelling =
            tokens.pp.identifier_spelling(builtin - 1, &length);
        /* (the C table knows stdarg_start by va_start alone) */
        const char *called = spelling;
        size_t called_length = length;
        if (length == 22 && !memcmp(spelling, "__builtin_stdarg_start", 22)) {
            called = "__builtin_va_start";
            called_length = 18;
        }
        made = cc::ast_builder_builtin_call(c, called, called_length, t,
                                            arguments.data(), count);
        if (memmem(spelling, length, "object_size", 11))
            object_sizes.append({.node = n, .made = made});
    } else {
        made = x86_header_call(call_node.callee(), arguments);
        if (!made)
            made = abs_call(call_node.callee(), arguments);
        if (!made)
            made = forwarded_call(call_node.callee(), t, arguments);
        if (!made) {
            note_call_may_throw(direct_callee, function_type);
            /* [impl.clang] the x64 CRT's _setjmp records the caller's frame
               from its second argument, which clang passes for the
               one-argument declaration of <setjmp.h> */
            if (tokens.files.behavior.microsoft_abi && direct_callee &&
                count == 1) {
                OwnedBuffer callee_name;
                spelling(direct_callee, callee_name);
                if (callee_name.size() == 7 &&
                    !memcmp(callee_name.data(), "_setjmp", 7)) {
                    uint32_t level = cc::ast_builder_integer(
                        c, cc::ast_builder_type_basic(cc::AstTypeInt), 0);
                    cc::AstQualifiedType address =
                        pointer_to(cc::ast_builder_type_basic(cc::AstTypeVoid));
                    arguments.append(cc::ast_builder_builtin_call(
                        c, "__builtin_frame_address", 23, address, &level, 1));
                    count = arguments.size();
                }
            }
            made = make(cc::AstNodeCall, t, callee,
                        cc::ast_builder_list(c, arguments.data(), count), count,
                        0, 0);
            psabi_call(n, made);
            if (uint32_t computed = math_call(call_node.callee(), made))
                made = computed;
        }
    }
    if (handed)
        made = comma(t, handed, made);
    if (member_pointer_call && in_place) {
        for (size_t i = through.size(); i; i--)
            made = comma(t, through[i - 1], made);
    } else if (member_pointer_call) {
        through.append(cc::ast_builder_node(c, cc::AstNodeExpression, t, made,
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
uint32_t CLowering::conditional_omitted(const SemanticNode &n,
                                        cc::AstQualifiedType t)
{
    if (!is_glvalue(n)) {
        uint32_t value = expression(
                     n.as<SemanticNode::Kind::Conditional>().omitted_operand()),
                 otherwise = expression(
                     n.as<SemanticNode::Kind::Conditional>().when_false());
        if (!value || !otherwise)
            return 0;
        return make(cc::AstNodeConditional, ast_unqualified_type(t), value, 0,
                    otherwise, 0, 0);
    }
    if (!in_function)
        return fail("a conditional with an omitted operand and an lvalue "
                    "result outside a function",
                    n.at);
    cc::AstQualifiedType pointer = pointer_to(t);
    uint32_t first = object(
                 n.as<SemanticNode::Kind::Conditional>().omitted_operand()),
             second =
                 object(n.as<SemanticNode::Kind::Conditional>().when_false());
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
        make(cc::AstNodeConditional, pointer, dereference(held(), t), held(),
             address_of(second, pointer), 0, 0);
    items[2] = cc::ast_builder_node(c, cc::AstNodeExpression, pointer, selected,
                                    0, 0, 0, 0);
    return dereference(statement_expression(pointer, block(items.data(), 3)),
                       t);
}

/* [expr.cond] */
uint32_t CLowering::conditional(const SemanticNode &n)
{
    auto conditional_node = n.as<SemanticNode::Kind::Conditional>();
    cc::AstQualifiedType t = type(n.type, n.at);
    if (!conditional_node.when_true())
        return conditional_omitted(n, t);
    if (!is_glvalue(n)) {
        /* [class.copy.elision]/1: a prvalue's result object is the
           selected operand's: neither is a temporary of its own */
        bool initializes = at_result_object;
        uint32_t condition = truth(expression(conditional_node.condition()));
        if (initializes)
            result_object = conditional_node.when_true();
        uint32_t second = expression(conditional_node.when_true());
        if (initializes)
            result_object = conditional_node.when_false();
        uint32_t third = expression(conditional_node.when_false());
        return make(cc::AstNodeConditional, ast_unqualified_type(t), condition,
                    second, third, 0, 0);
    }
    /* the object one of the operands is: its address selected */
    cc::AstQualifiedType pointer = pointer_to(t);
    uint32_t b = object(conditional_node.when_true()),
             c_ = object(conditional_node.when_false());
    if (!b || !c_)
        return 0;
    uint32_t selected =
        make(cc::AstNodeConditional, pointer,
             truth(expression(conditional_node.condition())),
             address_of(b, pointer), address_of(c_, pointer), 0, 0);
    return dereference(selected, t);
}

} // namespace cplusplus::lowering
