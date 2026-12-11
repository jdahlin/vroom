/* values.cpp: values: reads, constants, string literals, conversions (lower-internal.h) */

#include <array>
#include "lower-internal.h"
#include "frontend/cplusplus/sema/enum.h"
#include "frontend/cplusplus/print.h"

namespace cplusplus::lowering
{

/* ---- expressions ---------------------------------------------------- */

cc::AstQualifiedType CLowering::type_of(uint32_t n)
{
    return cc::ast_builder_ast(c)->nodes[n].ty;
}

/* a C comparison's or logical operator's int as the bool C++ gives */
uint32_t CLowering::to_bool(uint32_t int_value)
{
    return cast(int_value, cc::ast_builder_type_basic(cc::AstTypeBool),
                cc::AstCastBool);
}

/* a value whose truth is tested (the operand of !, && and ||, a
   condition): a conversion to bool tests as its operand does
   ([conv.bool]/1: "A zero value, null pointer value, or null member
   pointer value is converted to false; any other value is converted to
   true", as C's test against 0), so the int C's comparisons and logical
   operators give is tested without being made a bool first */
uint32_t CLowering::truth(uint32_t value)
{
    if (!value)
        return 0;
    const struct cc::Node &x = cc::ast_builder_ast(c)->nodes[value];
    if (x.op == cc::AstNodeCast && x.aux == cc::AstCastBool)
        return x.a;
    return value;
}

/* C adds a pointer and an integer of ptrdiff_t's type */
uint32_t CLowering::to_ptrdiff(uint32_t integer)
{
    cc::AstQualifiedType d = cc::ast_builder_type_ptrdiff(c);
    if (ast_unqualified_type(type_of(integer)) == d)
        return integer;
    return cast(integer, d, cc::AstCastInteger);
}

void CLowering::address_taken(uint32_t lvalue)
{
    const struct cc::Node &n = cc::ast_builder_ast(c)->nodes[lvalue];
    if (n.op == cc::AstNodeVariable)
        cc::ast_builder_symbol_flags_add(c, n.a, cc::AstSymbolFlagAddressTaken);
}

uint32_t CLowering::address_of(uint32_t lvalue, cc::AstQualifiedType pointer)
{
    address_taken(lvalue);
    return make(cc::AstNodeAddress, pointer, lvalue, 0, 0, 0, 0);
}

/* a glvalue as a C lvalue.  [expr.ass]/1 and [expr.pre.incr]/1: an
   assignment's or prefix increment's result is its left operand, an
   lvalue, which C's is not: *({ T *p; p = &lhs; *p op= rhs; p; }), the
   left operand evaluated once */
uint32_t CLowering::member_access(const SemanticNode &n, uint32_t object)
{
    const Entity &x = analysis.entity_table[n.as<node::Member>().member()];
    if (!is_reference(x.type) || is_reference(n.type))
        /* a reference member being initialized ([class.base.init]) is the
           pointer itself */
        return cc::ast_builder_member(c, object,
                                      c_fields[n.as<node::Member>().member()],
                                      type(n.type, n.at));
    /* [expr.ref]/6.1: a reference member is the object it refers to */
    uint32_t pointer = cc::ast_builder_member(
        c, object, c_fields[n.as<node::Member>().member()], type(x.type, n.at));
    return dereference(pointer, type(n.type, n.at));
}

uint32_t CLowering::object(SemanticIndex n)
{
    if (node(n).kind == node::Member &&
        !is_glvalue(node(node(n).as<node::Member>().object()))) {
        /* [expr.ref]/6.3: a member of a class prvalue is an xvalue; its
           object is the temporary the prvalue is materialized into
           ([class.temporary]/2) */
        uint32_t held = temporary_object(node(n).as<node::Member>().object());
        if (!held)
            return 0;
        return member_access(node(n), held);
    }
    if ((node(n).kind == node::Conditional || node(n).kind == node::Comma ||
         node(n).kind == node::StatementExpression ||
         node(n).kind == node::InitializerList) &&
        !is_glvalue(node(n)) &&
        record(node(n).type).kind == Type::Kind::ClassType)
        return temporary_object(n);
    uint32_t made = expression(n);
    if (!made)
        return 0;
    const struct cc::Node &x = cc::ast_builder_ast(c)->nodes[made];
    if ((x.flags & cc::AstNodeFlagLvalue) ||
        record(node(n).type).kind == Type::Kind::Function)
        return made;
    bool assigns = x.op == cc::AstNodeAssign ||
                   x.op == cc::AstNodePreIncrement ||
                   x.op == cc::AstNodePreDecrement;
    if (!assigns || !in_function)
        return fail("an assignment or increment used as an object", node(n).at);
    uint32_t left = x.a;
    cc::AstQualifiedType t = type_of(left);
    cc::AstQualifiedType pointer = pointer_to(t);
    uint32_t symbol = c_local(c, pointer);
    auto variable = [&] { return c_variable(c, symbol, pointer); };
    std::array<uint32_t, 4> items;
    items[0] = c_declare(c, symbol);
    items[1] =
        c_statement(c, assign(pointer, variable(), address_of(left, pointer)));
    /* the assignment, through p */
    uint32_t through = dereference(variable(), t);
    cc::ast_builder_ast(c)->nodes[made].a = through;
    items[2] = c_statement(c, made);
    items[3] = cc::ast_builder_node(c, cc::AstNodeExpression, pointer,
                                    variable(), 0, 0, 0, 0);
    uint32_t address = statement_expression(pointer, block(items.data(), 4));
    return dereference(address, t);
}

uint32_t CLowering::read(SemanticIndex n)
{
    const SemanticNode &x = node(n);
    cc::AstQualifiedType t = type(x.type, x.at);
    if (x.kind == node::Comma)
        return comma(ast_unqualified_type(t),
                     discard_written(x.as<node::Comma>().left()),
                     read(x.as<node::Comma>().right()));
    if (x.kind == node::Conditional && x.as<node::Conditional>().when_true())
        return make(cc::AstNodeConditional, ast_unqualified_type(t),
                    expression(x.as<node::Conditional>().condition()),
                    read(x.as<node::Conditional>().when_true()),
                    read(x.as<node::Conditional>().when_false()), 0, 0);
    /* [basic.def.odr]/4: a variable usable in constant expressions whose
       value is read is not odr-used; its value, which a static data member
       initialized in its class ([class.static.data]/4) needs, having no
       definition to read */
    /* (an address constant first: a pointer's value is not a scalar the
       fold keeps, "(approximate)" of a static constexpr const char *const
       read through a class member access) */
    if (x.kind == node::Entity) {
        const Entity &e = analysis.entity_table[x.as<node::Entity>().entity()];
        if (e.kind == Entity::Kind::Variable && e.constexpr_ && e.definition &&
            constants.address_constant(e.definition))
            return expression(e.definition);
    }
    if (constants.folded_read(x)) {
        SemanticNode value = x;
        value.value =
            analysis.entity_table[x.as<node::Entity>().entity()].value;
        value.evaluation = Constness::Constant;
        return constant(value);
    }
    /* (one of a 128-bit value: the evaluator's, wide_variables) */
    if (x.kind == node::Entity &&
        analysis.entity_table[x.as<node::Entity>().entity()].kind ==
            Entity::Kind::Variable &&
        analysis.entity_table[x.as<node::Entity>().entity()].wide_value)
        return wide_integer(x.type, analysis.wide_variable_value(
                                        x.as<node::Entity>().entity()));
    return expression(n);
}

/* [expr.context]/2: a discarded-value expression, evaluated for its
   effects; a glvalue comma or conditional selects no object then */
uint32_t CLowering::discard_written(SemanticIndex n)
{
    materialize_discarded = true;
    return discard(n);
}

uint32_t CLowering::discard(SemanticIndex n)
{
    const SemanticNode &x = node(n);
    bool materialize = materialize_discarded;
    materialize_discarded = false;
    if (x.kind == node::Comma) {
        /* a first: temporaries are destroyed in the reverse of the order
           they are lowered ([class.temporary]/4) */
        uint32_t a = discard_written(x.as<node::Comma>().left());
        materialize_discarded = materialize;
        uint32_t b = discard(x.as<node::Comma>().right());
        return comma(type_of(b), a, b);
    }
    if (x.kind == node::Conditional && x.as<node::Conditional>().when_true() &&
        is_glvalue(x))
        return make(cc::AstNodeConditional, void_type,
                    expression(x.as<node::Conditional>().condition()),
                    cast(discard(x.as<node::Conditional>().when_true()),
                         void_type, cc::AstCastVoid),
                    cast(discard(x.as<node::Conditional>().when_false()),
                         void_type, cc::AstCastVoid),
                    0, 0);
    /* [class.temporary]/2, /4: a discarded class prvalue is materialized,
       and destroyed at the end of the full-expression (a call's result is
       made so where it is lowered) */
    if (materialize && !is_glvalue(x) && x.kind != node::Call &&
        record(x.type).kind == Type::Kind::ClassType &&
        analysis.entity_table[record(x.type).entity].details().destructor)
        return temporary_object(n);
    return expression(n);
}

uint32_t CLowering::constant(const SemanticNode &n)
{
    const struct Type &r = record(n.type);
    /* [expr.type.conv]/2: T() of a pointer to member is its null value */
    if (r.kind == Type::Kind::PointerToMember && !n.value)
        return null_member_pointer(n.type, n.at);
    cc::AstQualifiedType t = type(n.type, n.at);
    if (r.kind == Type::Kind::Pointer ||
        (r.kind == Type::Kind::Fundamental &&
         r.fundamental == FundamentalType::StdNullptrT))
        return cast(cc::ast_builder_integer(
                        c, cc::ast_builder_type_basic(cc::AstTypeInt), 0),
                    ast_unqualified_type(t), cc::AstCastNullPointer);
    FundamentalType f = r.fundamental;
    if (r.kind == Type::Kind::Enumeration)
        f = analysis.as_enumeration(n.type)->underlying();
    else if (r.kind != Type::Kind::Fundamental)
        return fail("a constant of this type", n.at);
    /* ([ext:gnu_float128] a binary128 constant the evaluator made,
       bit_cast's, holds a double's value) */
    if (f == FundamentalType::Float128 && n.evaluation == Constness::Constant)
        return cc::ast_builder_floating(c, t, floating_value(n.value));
    if (f == FundamentalType::LongDouble) {
        if (n.evaluation == Constness::Constant)
            return cc::ast_builder_floating(c, t, floating_value(n.value));
        OwnedBuffer sp;
        analysis.token_spelling(n.at, sp.get());
        if (sp.size()) {
            size_t len = sp.size();
            while (len > 0 &&
                   (sp.data()[len - 1] == 'l' || sp.data()[len - 1] == 'L' ||
                    sp.data()[len - 1] == 'f' || sp.data()[len - 1] == 'F'))
                len--;
            return cc::ast_builder_floating_literal(c, t, sp.data(), len);
        }
        return fail("a floating constant of this type", n.at);
    }
    if (n.evaluation != Constness::Constant)
        return fail("a constant whose value analysis does not know", n.at);
    switch (f) {
    case FundamentalType::Float:
    case FundamentalType::Double: {
        /* A float constant normally reaches C as a double. Use an exact
           bit cast when narrowing that double would quiet a signaling NaN. */
        if (f == FundamentalType::Float && floating_is_signaling_nan(n.value)) {
            uint32_t bits = cc::ast_builder_integer(
                c, cc::ast_builder_type_basic(cc::AstTypeUnsignedInt),
                float_storage_bits(n.value));
            return cast(bits, t, cc::AstCastBitCast);
        }
        double d = 0;
        memcpy(&d, &n.value, sizeof d);
        return cc::ast_builder_floating(c, t, d);
    }
    case FundamentalType::LongDouble:
        return fail("a floating constant of this type", n.at);
    case FundamentalType::Float16:
    case FundamentalType::Bfloat16: {
        /* the 16 bits themselves: no conversion from a double */
        uint32_t half = 0;
        if (f == FundamentalType::Float16)
            half = half_storage_bits(n.value);
        else
            half = float_storage_bits(n.value) >> 16;
        uint32_t bits = cc::ast_builder_integer(
            c, cc::ast_builder_type_basic(cc::AstTypeUnsignedShort), half);
        return cast(bits, t, cc::AstCastBitCast);
    }
    default:
        return cc::ast_builder_integer(c, ast_unqualified_type(t),
                                       static_cast<int64_t>(n.value));
    }
}

/* [lex.string]: an lvalue array of the literal's code units and a '\0' */
uint32_t CLowering::string_literal(const SemanticNode &n)
{
    StringLiteralData data;
    string_literal_data(analysis, n, data);
    return cc::ast_builder_string(c, type(record(n.type).operand, n.at),
                                  data.bytes.data(), data.count, data.size,
                                  data.kind);
}

/* [ext:clang_source_location] the place is the call's inside a default
   argument (default_argument), else where the builtin is written */
/* two presumed file names, either of them null for none, are the same */
static bool same_file(const char *a, const char *b)
{
    if (!a)
        a = "";
    if (!b)
        b = "";
    return !strcmp(a, b);
}

uint32_t CLowering::SourceLocation(const SemanticNode &n)
{
    TokenIndex at = n.at;
    EntityIndex function = n.as<node::SourceLocation>().function();
    auto which = static_cast<SourceLocationBuiltin>(n.op);
    /* (a constant value's object stays where it was made) */
    if (call_site_at && which != SourceLocationBuiltin::PlacedObject) {
        at = call_site_at;
        function = call_site_function;
    }
    SourcePosition p = tokens.position(at);
    cc::AstQualifiedType t = ast_unqualified_type(type(n.type, n.at));
    if (which == SourceLocationBuiltin::Line)
        return cc::ast_builder_integer(c, t, p.line);
    if (which == SourceLocationBuiltin::Column)
        return cc::ast_builder_integer(c, t, p.column);
    auto make_cstr = [&](const char *str, size_t len,
                         cc::AstQualifiedType ptr_t) {
        OwnedArray<uint8_t> bytes;
        bytes.resize(len + 1);
        for (size_t i = 0; i < len; i++)
            bytes[i] = static_cast<uint8_t>(str[i]);
        bytes[len] = 0;
        cc::AstQualifiedType ch = cc::ast_builder_type_qualified(
            c, cc::ast_builder_type_basic(cc::AstTypeChar),
            cc::AstQualifierConst);
        uint32_t array = cc::ast_builder_string(
            c, ch, bytes.data(), bytes.size(), 1, lex::LexTokenString);
        /* (CodegenReferenceString, codegen-internal.h) */
        location_reference =
            (1U << 28) | cc::ast_builder_string_index(c, array);
        return cast(array, ptr_t, cc::AstCastArrayDecay);
    };
    if (which == SourceLocationBuiltin::Object ||
        which == SourceLocationBuiltin::PlacedObject) {
        QualifiedType pointee = record(n.type).operand;
        cc::AstQualifiedType impl_t = type(pointee, n.at);
        for (const EmittedSourceLocation &e : source_locations)
            if (e.line == p.line && e.column == p.column &&
                e.function == function && same_file(e.file, p.file_name)) {
                uint32_t var = c_variable(c, e.symbol, impl_t);
                address_taken(var);
                location_reference = e.symbol;
                return address_of(var, t);
            }
        const char *fname = "";
        if (p.file_name)
            fname = p.file_name;
        /* (the function's name as __PRETTY_FUNCTION__ has it) */
        OwnedBuffer func_text;
        if (function &&
            !analysis.predefined_name_text(function, PredefinedNameForm::Pretty,
                                           func_text, n.at))
            spelling(function, func_text);
        /* the object is { const char *file, *function; unsigned line,
           column; }: the strings' addresses and the numbers, little-endian */
        auto string_reference = [&](const char *str, size_t len) {
            OwnedArray<uint8_t> chars;
            chars.resize(len + 1);
            for (size_t i = 0; i < len; i++)
                chars[i] = static_cast<uint8_t>(str[i]);
            chars[len] = 0;
            /* (CodegenReferenceString, codegen-internal.h) */
            return (1U << 28) |
                   cc::ast_builder_string_data(c, chars.data(), chars.size(), 1,
                                               lex::LexTokenString);
        };
        std::array<cc::RawRelocation, 2> addresses = {};
        addresses[0] = {.offset = 0,
                        .reference = string_reference(fname, strlen(fname)),
                        .addend = 0,
                        .size = 8};
        addresses[1] = {
            .offset = 8,
            .reference = string_reference(func_text.data(), func_text.size()),
            .addend = 0,
            .size = 8};
        std::array<uint8_t, 24> object = {};
        for (uint32_t i = 0; i < 4; i++) {
            object[16 + i] = static_cast<uint8_t>(p.line >> (8 * i));
            object[20 + i] = static_cast<uint8_t>(p.column >> (8 * i));
        }
        OwnedBuffer sym_name;
        print(sym_name.get(), ".L__srcloc.", ++generated_suffix);
        uint32_t s = cc::ast_builder_symbol(c, cc::AstSymbolVariable,
                                            sym_name.data(), sym_name.size(),
                                            impl_t, cc::AstStorageStatic, 0, 0);
        cc::ast_builder_toplevel(c, s);
        cc::ast_builder_symbol_raw_data(c, s, object.data(), object.size(),
                                        addresses.data(), addresses.size());
        cc::ast_builder_symbol_flags_add(
            c, s, cc::AstSymbolFlagDefined | cc::AstSymbolFlagUsed);
        source_locations.append({.file = p.file_name,
                                 .line = p.line,
                                 .column = p.column,
                                 .function = function,
                                 .symbol = s});
        location_reference = s;
        uint32_t var = c_variable(c, s, impl_t);
        address_taken(var);
        return address_of(var, t);
    }
    OwnedBuffer text;
    if (which == SourceLocationBuiltin::Function) {
        if (function)
            spelling(function, text);
    } else {
        const char *name = p.file_name;
        if (which == SourceLocationBuiltin::FileName) {
            const char *slash = strrchr(name, '/');
            if (slash)
                name = slash + 1;
        }
        common::buffer_string_append(text.get(), name);
    }
    return make_cstr(text.data(), text.size(), t);
}

/* [dcl.fct.def.general]/8: the function's name as a string constant */
uint32_t CLowering::predefined_name(const SemanticNode &n)
{
    StringLiteralData data;
    predefined_name_data(analysis, n, data);
    return cc::ast_builder_string(c, type(record(n.type).operand, n.at),
                                  data.bytes.data(), data.count, data.size,
                                  data.kind);
}

/* [dcl.fct.default]/5: the argument's builtins are those of the call */
uint32_t CLowering::default_argument(const SemanticNode &n)
{
    TokenIndex outer_at = call_site_at;
    EntityIndex outer_function = call_site_function;
    if (!outer_at) {
        call_site_at = n.at;
        call_site_function = n.as<node::DefaultArgument>().function();
    }
    uint32_t made = expression(n.as<node::DefaultArgument>().initializer());
    call_site_at = outer_at;
    call_site_function = outer_function;
    return made;
}

uint32_t CLowering::conversion(const SemanticNode &n)
{
    auto conversion_node = n.as<node::Conversion>();
    cc::AstQualifiedType t = ast_unqualified_type(type(n.type, n.at));
    switch (n.conversion()) {
    case ConversionKind::LvalueToRvalue:
        /* [dcl.init.list]/5: a std::initializer_list's pointer to its
           backing array (backing_array): the array's address, said so for
           code generation, which must keep the frame while it is held (no
           sibling call) */
        if (node(conversion_node.operand()).kind == node::CompoundLiteral &&
            record(node(conversion_node.operand()).type).kind ==
                Type::Kind::Array) {
            uint32_t array = object(conversion_node.operand());
            address_taken(array);
            return cast(array, t, cc::AstCastArrayDecay);
        }
        /* [ext:clang_atomic] an atomic object's value: C's atomic load, a
           conversion of the atomic lvalue to its value type */
        if (analysis
                .type_table[node(conversion_node.operand()).type.unqualified()]
                .kind == Type::Kind::Atomic) {
            /* (a constant's value, of the value type: clang folds a
               constexpr atomic's read) */
            const SemanticNode &object = node(conversion_node.operand());
            if (constants.folded_read(object)) {
                SemanticNode value = object;
                value.value =
                    analysis.entity_table[object.as<node::Entity>().entity()]
                        .value;
                value.type = n.type;
                value.evaluation = Constness::Constant;
                return constant(value);
            }
            return cast(read(conversion_node.operand()), t, cc::AstCastNop);
        }
        {
            /* [expr.const]/5.8.1: a constexpr pointer variable is usable
               in constant expressions, its read the constant its
               initializer is (clang folds it: the variable is not emitted
               for a read) */
            const SemanticNode &object = node(conversion_node.operand());
            if (object.kind == node::Entity) {
                const Entity &x =
                    analysis.entity_table[object.as<node::Entity>().entity()];
                if (x.kind == Entity::Kind::Variable && x.constexpr_ &&
                    x.definition && !x.type.cv().has(cv_volatile) &&
                    analysis.type_table[x.type.unqualified()].kind ==
                        Type::Kind::Pointer &&
                    analysis.type_table[node(x.definition).type.unqualified()]
                            .kind == Type::Kind::Pointer)
                    return expression(x.definition);
            }
        }
        return read(conversion_node.operand());
    case ConversionKind::ArrayToPointer: {
        uint32_t a = object(conversion_node.operand());
        address_taken(a);
        return cast(a, t, cc::AstCastArrayDecay);
    }
    case ConversionKind::FunctionToPointer:
        return cast(expression(conversion_node.operand()), t,
                    cc::AstCastFunctionDecay);
    case ConversionKind::Integral:
        return cast(expression(conversion_node.operand()), t,
                    cc::AstCastInteger);
    case ConversionKind::Floating:
        return cast(expression(conversion_node.operand()), t,
                    cc::AstCastFloatToFloat);
    case ConversionKind::FloatingIntegral: {
        const struct Type &to = record(n.type);
        bool to_floating = to.fundamental == FundamentalType::Float ||
                           to.fundamental == FundamentalType::Double ||
                           to.fundamental == FundamentalType::LongDouble ||
                           to.fundamental == FundamentalType::Float16;
        if (to_floating)
            return cast(expression(conversion_node.operand()), t,
                        cc::AstCastIntegerToFloat);
        return cast(expression(conversion_node.operand()), t,
                    cc::AstCastFloatToInteger);
    }
    case ConversionKind::Boolean:
        if (record(node(conversion_node.operand()).type).kind ==
            Type::Kind::PointerToMember)
            return member_pointer_test(conversion_node.operand(), n.at);
        return cast(expression(conversion_node.operand()), t, cc::AstCastBool);
    case ConversionKind::NullMemberPointer:
    case ConversionKind::MemberPointerToDerived:
    case ConversionKind::MemberPointerToBase:
        return member_pointer_conversion(n);
    case ConversionKind::MemberPointerQualification:
        return expression(conversion_node.operand());
    case ConversionKind::NullPointer: {
        /* [conv.ptr]/1: "A null pointer constant can be converted to a
           pointer type; the result is the null pointer value of that
           type"; the constant has no effect to keep */
        uint32_t zero = cc::ast_builder_integer(
            c, cc::ast_builder_type_basic(cc::AstTypeInt), 0);
        uint32_t null = cast(zero, t, cc::AstCastNullPointer);
        if (node(conversion_node.operand()).evaluation == Constness::Constant)
            return null;
        /* a prvalue of type std::nullptr_t that is no constant (a call's
           result) is evaluated, its value the null pointer ([conv.ptr]/1;
           clang's Sema: return invalidNRVO(), a lambda that resets the
           named return information) */
        uint32_t operand = expression(conversion_node.operand());
        if (!operand)
            return 0;
        return comma(t, cast(operand, void_type, cc::AstCastVoid), null);
    }
    case ConversionKind::Pointer:
    case ConversionKind::QualificationCast:
    case ConversionKind::PointerCast:
        return cast(expression(conversion_node.operand()), t,
                    cc::AstCastPointerToPointer);
    case ConversionKind::DynamicCastReference: {
        /* [abi:dynamic_cast] on the object's address, never null;
           [expr.dynamic.cast]/9: __cxa_bad_cast where the result is */
        if (!collecting)
            return fail("a dynamic_cast to a reference outside a statement",
                        n.at);
        cc::AstQualifiedType vp = pointer_to(void_type);
        cc::AstQualifiedType ptrdiff =
            cc::ast_builder_type_basic(cc::AstTypeLong);
        uint32_t src_ti = typeinfo_address(
            analysis
                .type_table[node(conversion_node.operand()).type.unqualified()]
                .operand.unqualified(),
            n.at);
        uint32_t dst_ti = typeinfo_address(
            analysis.type_table[n.type.unqualified()].operand.unqualified(),
            n.at);
        uint32_t operand = expression(conversion_node.operand());
        if (!src_ti || !dst_ti || !operand)
            return 0;
        std::array<cc::AstQualifiedType, 4> params = {vp, vp, vp, ptrdiff};
        std::array<uint32_t, 4> args = {
            cast(operand, vp, cc::AstCastPointerToPointer), src_ti, dst_ti,
            cc::ast_builder_integer(c, ptrdiff, -1)};
        uint32_t call = runtime_call(cxa_dynamic_cast, "__dynamic_cast", vp,
                                     params.data(), args.data(), 4);
        cc::AstQualifiedType result = ast_unqualified_type(t);
        uint32_t found = full_expression_temporary(result);
        uint32_t set = assign(result, c_variable(c, found, result),
                              cast(call, result, cc::AstCastPointerToPointer));
        uint32_t bad = runtime_call(cxa_bad_cast, "__cxa_bad_cast", void_type,
                                    nullptr, nullptr, 0);
        uint32_t checked = make(
            cc::AstNodeConditional, result, truth(c_variable(c, found, result)),
            c_variable(c, found, result),
            comma(result, bad, c_variable(c, found, result)), 0, 0);
        return comma(result, set, checked);
    }
    case ConversionKind::DynamicCast: {
        /* [abi:dynamic_cast]: void *__dynamic_cast(const void *sub,
           const __class_type_info *src, const __class_type_info *dst,
           ptrdiff_t src2dst_offset); null pointer yields null without calling
           __dynamic_cast */
        Reread r;
        uint32_t first =
            read_first(conversion_node.operand(), r,
                       "a dynamic_cast operand with side effects outside a "
                       "statement");
        if (!first)
            return 0;
        cc::AstQualifiedType vp = pointer_to(void_type);
        cc::AstQualifiedType ptrdiff =
            cc::ast_builder_type_basic(cc::AstTypeLong);
        const struct Type &pointee =
            record(analysis.type_table[n.type.unqualified()].operand);
        if (pointee.kind == Type::Kind::Fundamental &&
            pointee.fundamental == FundamentalType::Void) {
            /* [expr.dynamic.cast]/7: the most derived object, the offset to
               top ([abi:vtable-components]) from the object */
            uint32_t second = read_again(r);
            uint32_t moved = table_adjusted(second, read_again(r), -2, t);
            if (!moved)
                return 0;
            uint32_t null = cast(cc::ast_builder_integer(c, ptrdiff, 0), t,
                                 cc::AstCastNullPointer);
            return make(cc::AstNodeConditional, ast_unqualified_type(t),
                        truth(first), moved, null, 0, 0);
        }
        uint32_t src_ti = typeinfo_address(
            analysis
                .type_table[node(conversion_node.operand()).type.unqualified()]
                .operand.unqualified(),
            n.at);
        uint32_t dst_ti = typeinfo_address(
            analysis.type_table[n.type.unqualified()].operand.unqualified(),
            n.at);
        if (!src_ti || !dst_ti)
            return 0;
        uint32_t sub = cast(read_again(r), vp, cc::AstCastPointerToPointer);
        std::array<cc::AstQualifiedType, 4> params = {vp, vp, vp, ptrdiff};
        std::array<uint32_t, 4> args = {
            sub, src_ti, dst_ti, cc::ast_builder_integer(c, ptrdiff, -1)};
        uint32_t call = runtime_call(cxa_dynamic_cast, "__dynamic_cast", vp,
                                     params.data(), args.data(), 4);
        uint32_t null_src =
            cast(cc::ast_builder_integer(c, ptrdiff, 0),
                 type(node(conversion_node.operand()).type, n.at),
                 cc::AstCastIntegerToPointer);
        uint32_t null_dst = cast(cc::ast_builder_integer(c, ptrdiff, 0), t,
                                 cc::AstCastIntegerToPointer);
        uint32_t nonnull =
            make(cc::AstNodeBinary, cc::ast_builder_type_basic(cc::AstTypeInt),
                 first, null_src, 0, lex::LexTokenExclamationEqual, 0);
        return make(cc::AstNodeConditional, ast_unqualified_type(t), nonnull,
                    cast(call, t, cc::AstCastPointerToPointer), null_dst, 0, 0);
    }
    case ConversionKind::DerivedToBase:
        if (analysis.entity_table[n.as<node::Conversion>().base_subobject()]
                .virtual_base) {
            /* [class.mi]/4: a virtual base, where the object's virtual
               table says ([abi:vtable-components] vbase offset); in a
               complete object constructor or destructor, *this is a
               complete object whose layout gives the offset */
            EntityIndex k =
                analysis.entity_table[n.as<node::Conversion>().base_subobject()]
                    .enclosing;
            EntityIndex v =
                record(
                    analysis
                        .entity_table[n.as<node::Conversion>().base_subobject()]
                        .type)
                    .entity;
            if ((structor_variant == 1 || structor_variant == 3) &&
                k == structor_class && at_this(conversion_node.operand())) {
                uint32_t p = expression(conversion_node.operand());
                if (!p)
                    return 0;
                return offset_pointer(
                    p,
                    static_cast<int64_t>(
                        analysis
                            .entity_table[n.as<node::Conversion>()
                                              .base_subobject()]
                            .details()
                            .offset),
                    t);
            }
            /* the pointer read three times: a temporary holds one with
               side effects */
            Reread r;
            uint32_t first =
                read_first(conversion_node.operand(), r,
                           "a pointer to a virtual base of an expression with "
                           "side effects outside a statement");
            if (!first)
                return 0;
            uint32_t second = read_again(r);
            uint32_t third = read_again(r);
            if (node(conversion_node.operand()).kind == node::Address) {
                if (!r.symbol)
                    return virtual_base_address(first, second, k, v, t);
                /* (first sets the temporary: before either read, the
                   operands of an address being unsequenced) */
                uint32_t moved = virtual_base_address(second, third, k, v, t);
                if (!moved)
                    return 0;
                return comma(ast_unqualified_type(t), first, moved);
            }
            uint32_t null =
                cast(cc::ast_builder_integer(
                         c, cc::ast_builder_type_basic(cc::AstTypeInt), 0),
                     t, cc::AstCastNullPointer);
            return make(
                cc::AstNodeConditional, ast_unqualified_type(t), truth(first),
                virtual_base_address(second, third, k, v, t), null, 0, 0);
        }
        /* [conv.ptr]/3: a base at offset 0 (which analysis makes sure
           of): the same address, a null pointer one too */
        if (analysis.entity_table[n.as<node::Conversion>().base_subobject()]
                .details()
                .offset)
            return null_checked_offset(
                n,
                static_cast<int64_t>(
                    analysis
                        .entity_table[n.as<node::Conversion>().base_subobject()]
                        .details()
                        .offset),
                t);
        return cast(expression(conversion_node.operand()), t,
                    cc::AstCastPointerToPointer);
    case ConversionKind::BaseToDerived:
        /* [expr.static.cast]/11: "the resulting pointer points to the
           enclosing object of type D": the base's offset subtracted */
        if (analysis.entity_table[n.as<node::Conversion>().base_subobject()]
                .details()
                .offset)
            return null_checked_offset(
                n,
                -static_cast<int64_t>(
                    analysis
                        .entity_table[n.as<node::Conversion>().base_subobject()]
                        .details()
                        .offset),
                t);
        return cast(expression(conversion_node.operand()), t,
                    cc::AstCastPointerToPointer);
    case ConversionKind::PointerToIntegral:
        return cast(expression(conversion_node.operand()), t,
                    cc::AstCastPointerToInteger);
    case ConversionKind::BitCast:
        /* an array operand, an lvalue: its bytes read as the type */
        if (record(node(conversion_node.operand()).type).kind ==
            Type::Kind::Array)
            return dereference(
                cast(address_of(
                         expression(conversion_node.operand()),
                         pointer_to(
                             type(node(conversion_node.operand()).type, n.at))),
                     pointer_to(t), cc::AstCastPointerToPointer),
                t);
        return cast(expression(conversion_node.operand()), t,
                    cc::AstCastBitCast);
    case ConversionKind::VectorCast: {
        int kind = cc::AstCastVectorBits;
        if (is_vector_kind(record(n.type).kind))
            kind = cc::AstCastUnion;
        if (is_vector_kind(record(n.type).kind) &&
            is_vector_kind(record(node(conversion_node.operand()).type).kind))
            kind = cc::AstCastNop;
        return cast(expression(conversion_node.operand()), t, kind);
    }
    case ConversionKind::VectorSplat:
        return cast(expression(conversion_node.operand()), t, cc::AstCastSplat);
    case ConversionKind::VectorConvert:
        return cc::ast_builder_convert_vector(
            c, t, expression(conversion_node.operand()));
    case ConversionKind::IntegralToPointer:
        return cast(expression(conversion_node.operand()), t,
                    cc::AstCastIntegerToPointer);
    case ConversionKind::ToVoid:
        return cast(discard_written(conversion_node.operand()), void_type,
                    cc::AstCastVoid);
    case ConversionKind::TypeIdentification:
        break;
    }
    return fail("a conversion", n.at);
}

} // namespace cplusplus::lowering
