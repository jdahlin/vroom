/* values.cpp: values: reads, constants, string literals, conversions (lower-internal.h) */
#include <array>
#include "lower-internal.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus::lowering
{

/* ---- expressions ---------------------------------------------------- */

cc::ast_qualified_type c_lowering::type_of(uint32_t n)
{
    return cc::ast_builder_ast(c)->nodes[n].ty;
}

/* a C comparison's or logical operator's int as the bool C++ gives */
uint32_t c_lowering::to_bool(uint32_t int_value)
{
    return cast(int_value, cc::ast_builder_type_basic(cc::AST_TYPE_BOOL),
                cc::AST_CAST_BOOL);
}

/* a value whose truth is tested (the operand of !, && and ||, a
   condition): a conversion to bool tests as its operand does
   ([conv.bool]/1: "A zero value, null pointer value, or null member
   pointer value is converted to false; any other value is converted to
   true", as C's test against 0), so the int C's comparisons and logical
   operators give is tested without being made a bool first */
uint32_t c_lowering::truth(uint32_t value)
{
    if (!value)
        return 0;
    const struct cc::node &x = cc::ast_builder_ast(c)->nodes[value];
    if (x.op == cc::AST_NODE_CAST && x.aux == cc::AST_CAST_BOOL)
        return x.a;
    return value;
}

/* C adds a pointer and an integer of ptrdiff_t's type */
uint32_t c_lowering::to_ptrdiff(uint32_t integer)
{
    cc::ast_qualified_type d = cc::ast_builder_type_ptrdiff(c);
    if (ast_unqualified_type(type_of(integer)) == d)
        return integer;
    return cast(integer, d, cc::AST_CAST_INTEGER);
}

void c_lowering::address_taken(uint32_t lvalue)
{
    const struct cc::node &n = cc::ast_builder_ast(c)->nodes[lvalue];
    if (n.op == cc::AST_NODE_VARIABLE)
        cc::ast_builder_symbol_flags_add(c, n.a,
                                         cc::AST_SYMBOL_FLAG_ADDRESS_TAKEN);
}

uint32_t c_lowering::address_of(uint32_t lvalue, cc::ast_qualified_type pointer)
{
    address_taken(lvalue);
    return make(cc::AST_NODE_ADDRESS, pointer, lvalue, 0, 0, 0, 0);
}

/* a glvalue as a C lvalue.  [expr.ass]/1 and [expr.pre.incr]/1: an
   assignment's or prefix increment's result is its left operand, an
   lvalue, which C's is not: *({ T *p; p = &lhs; *p op= rhs; p; }), the
   left operand evaluated once */
uint32_t c_lowering::member_access(const semantic_node &n, uint32_t object)
{
    const entity &x = analysis.entity_table[n.entity_b()];
    if (!is_reference(x.type) || is_reference(n.type))
        /* a reference member being initialized ([class.base.init]) is the
           pointer itself */
        return cc::ast_builder_member(c, object, c_fields[n.entity_b()],
                                      type(n.type, n.at));
    /* [expr.ref]/6.1: a reference member is the object it refers to */
    uint32_t pointer = cc::ast_builder_member(c, object, c_fields[n.entity_b()],
                                              type(x.type, n.at));
    return dereference(pointer, type(n.type, n.at));
}

uint32_t c_lowering::object(uint32_t n)
{
    if (node(n).kind == semantic_node::Kind::member &&
        !is_glvalue(node(node(n).a))) {
        /* [expr.ref]/6.3: a member of a class prvalue is an xvalue; its
           object is the temporary the prvalue is materialized into
           ([class.temporary]/2) */
        uint32_t held = temporary_object(node(n).a);
        if (!held)
            return 0;
        return member_access(node(n), held);
    }
    if ((node(n).kind == semantic_node::Kind::conditional ||
         node(n).kind == semantic_node::Kind::comma ||
         node(n).kind == semantic_node::Kind::initializer_list) &&
        !is_glvalue(node(n)) &&
        record(node(n).type).kind == type::Kind::class_type)
        return temporary_object(n);
    uint32_t made = expression(n);
    if (!made)
        return 0;
    const struct cc::node &x = cc::ast_builder_ast(c)->nodes[made];
    if ((x.flags & cc::AST_NODE_FLAG_LVALUE) ||
        record(node(n).type).kind == type::Kind::function)
        return made;
    bool assigns = x.op == cc::AST_NODE_ASSIGN ||
                   x.op == cc::AST_NODE_PRE_INCREMENT ||
                   x.op == cc::AST_NODE_PRE_DECREMENT;
    if (!assigns || !in_function)
        return fail("an assignment or increment used as an object", node(n).at);
    uint32_t left = x.a;
    cc::ast_qualified_type t = type_of(left);
    cc::ast_qualified_type pointer = pointer_to(t);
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
    items[3] = cc::ast_builder_node(c, cc::AST_NODE_EXPRESSION, pointer,
                                    variable(), 0, 0, 0, 0);
    uint32_t address = statement_expression(pointer, block(items.data(), 4));
    return dereference(address, t);
}

/* [conv.lval]/3.4: the value of a glvalue: "the value contained in the
   object indicated by the glvalue is the prvalue result".  C reads an
   lvalue where it is used as a value; a comma's or conditional's glvalue
   is read in each operand, and an assignment's value is the one stored */
bool c_lowering::folded_read(const semantic_node &x) const
{
    /* (not x.evaluation: a glvalue naming an automatic variable is no
       constant expression, its read is [expr.const]/5.8) */
    return x.kind == semantic_node::Kind::entity &&
           !analysis.entity_table[x.entity_a()].type.cv().has(cv_volatile) &&
           analysis.entity_table[x.entity_a()].kind == entity::Kind::variable &&
           analysis.entity_table[x.entity_a()].usable == constness::constant &&
           /* (a class object or a vector has no scalar value to fold: its
              definition is read) */
           record(x.type).kind != type::Kind::class_type &&
           !is_vector_kind(record(x.type).kind);
}

uint32_t c_lowering::read(uint32_t n)
{
    const semantic_node &x = node(n);
    cc::ast_qualified_type t = type(x.type, x.at);
    if (x.kind == semantic_node::Kind::comma)
        return comma(ast_unqualified_type(t), discard_written(x.a), read(x.b));
    if (x.kind == semantic_node::Kind::conditional && x.b)
        return make(cc::AST_NODE_CONDITIONAL, ast_unqualified_type(t),
                    expression(x.a), read(x.b), read(x.c), 0, 0);
    /* [basic.def.odr]/4: a variable usable in constant expressions whose
       value is read is not odr-used; its value, which a static data member
       initialized in its class ([class.static.data]/4) needs, having no
       definition to read */
    /* (an address constant first: a pointer's value is not a scalar the
       fold keeps, "(approximate)" of a static constexpr const char *const
       read through a class member access) */
    if (x.kind == semantic_node::Kind::entity) {
        const entity &e = analysis.entity_table[x.entity_a()];
        if (e.kind == entity::Kind::variable && e.constexpr_ && e.definition &&
            address_constant(e.definition))
            return expression(e.definition);
    }
    if (folded_read(x)) {
        semantic_node value = x;
        value.value = analysis.entity_table[x.entity_a()].value;
        value.evaluation = constness::constant;
        return constant(value);
    }
    /* (one of a 128-bit value: the evaluator's, wide_variables) */
    if (x.kind == semantic_node::Kind::entity &&
        analysis.entity_table[x.entity_a()].kind == entity::Kind::variable &&
        analysis.entity_table[x.entity_a()].wide_value)
        return wide_integer(x.type, analysis.wide_variable_value(x.entity_a()));
    return expression(n);
}

/* [expr.context]/2: a discarded-value expression, evaluated for its
   effects; a glvalue comma or conditional selects no object then */
uint32_t c_lowering::discard_written(uint32_t n)
{
    materialize_discarded = true;
    return discard(n);
}

uint32_t c_lowering::discard(uint32_t n)
{
    const semantic_node &x = node(n);
    bool materialize = materialize_discarded;
    materialize_discarded = false;
    if (x.kind == semantic_node::Kind::comma) {
        /* a first: temporaries are destroyed in the reverse of the order
           they are lowered ([class.temporary]/4) */
        uint32_t a = discard_written(x.a);
        materialize_discarded = materialize;
        uint32_t b = discard(x.b);
        return comma(type_of(b), a, b);
    }
    if (x.kind == semantic_node::Kind::conditional && x.b && is_glvalue(x))
        return make(cc::AST_NODE_CONDITIONAL, void_type, expression(x.a),
                    cast(discard(x.b), void_type, cc::AST_CAST_VOID),
                    cast(discard(x.c), void_type, cc::AST_CAST_VOID), 0, 0);
    /* [class.temporary]/2, /4: a discarded class prvalue is materialized,
       and destroyed at the end of the full-expression (a call's result is
       made so where it is lowered) */
    if (materialize && !is_glvalue(x) && x.kind != semantic_node::Kind::call &&
        record(x.type).kind == type::Kind::class_type &&
        analysis.entity_table[record(x.type).entity].details().destructor)
        return temporary_object(n);
    return expression(n);
}

uint32_t c_lowering::constant(const semantic_node &n)
{
    const struct type &r = record(n.type);
    /* [expr.type.conv]/2: T() of a pointer to member is its null value */
    if (r.kind == type::Kind::pointer_to_member && !n.value)
        return null_member_pointer(n.type, n.at);
    cc::ast_qualified_type t = type(n.type, n.at);
    if (r.kind == type::Kind::pointer ||
        (r.kind == type::Kind::fundamental &&
         r.fundamental == fundamental_type::std_nullptr_t))
        return cast(cc::ast_builder_integer(
                        c, cc::ast_builder_type_basic(cc::AST_TYPE_INT), 0),
                    ast_unqualified_type(t), cc::AST_CAST_NULL_POINTER);
    fundamental_type f = r.fundamental;
    if (r.kind == type::Kind::enumeration)
        f = analysis.as_enumeration(n.type)->underlying();
    else if (r.kind != type::Kind::fundamental)
        return fail("a constant of this type", n.at);
    /* ([ext:gnu_float128] a binary128 constant the evaluator made,
       bit_cast's, holds a double's value) */
    if (f == fundamental_type::float128 && n.evaluation == constness::constant)
        return cc::ast_builder_floating(c, t, floating_value(n.value));
    if (f == fundamental_type::long_double) {
        if (n.evaluation == constness::constant)
            return cc::ast_builder_floating(c, t, floating_value(n.value));
        owned_buffer sp;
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
    if (n.evaluation != constness::constant)
        return fail("a constant whose value analysis does not know", n.at);
    switch (f) {
    case fundamental_type::float_:
    case fundamental_type::double_: {
        /* A float constant normally reaches C as a double. Use an exact
           bit cast when narrowing that double would quiet a signaling NaN. */
        if (f == fundamental_type::float_ &&
            floating_is_signaling_nan(n.value)) {
            uint32_t bits = cc::ast_builder_integer(
                c, cc::ast_builder_type_basic(cc::AST_TYPE_UNSIGNED_INT),
                float_storage_bits(n.value));
            return cast(bits, t, cc::AST_CAST_BIT_CAST);
        }
        double d;
        memcpy(&d, &n.value, sizeof d);
        return cc::ast_builder_floating(c, t, d);
    }
    case fundamental_type::long_double:
        return fail("a floating constant of this type", n.at);
    case fundamental_type::float16:
    case fundamental_type::bfloat16: {
        /* the 16 bits themselves: no conversion from a double */
        uint32_t half = 0;
        if (f == fundamental_type::float16)
            half = half_storage_bits(n.value);
        else
            half = float_storage_bits(n.value) >> 16;
        uint32_t bits = cc::ast_builder_integer(
            c, cc::ast_builder_type_basic(cc::AST_TYPE_UNSIGNED_SHORT), half);
        return cast(bits, t, cc::AST_CAST_BIT_CAST);
    }
    default:
        return cc::ast_builder_integer(c, ast_unqualified_type(t),
                                       static_cast<int64_t>(n.value));
    }
}

/* [lex.string]: an lvalue array of the literal's code units and a '\0' */
uint32_t c_lowering::string_literal(const semantic_node &n)
{
    const token &t = tokens[n.at];
    qualified_type element = record(n.type).operand;
    const struct type &e = record(element);
    uint8_t size = 1;
    uint8_t kind = lex::LEX_TOKEN_STRING;
    switch (e.fundamental) {
    case fundamental_type::char16_t_:
        size = 2;
        kind = lex::LEX_TOKEN_UTF16_STRING;
        break;
    case fundamental_type::char32_t_:
        size = 4;
        kind = lex::LEX_TOKEN_UTF32_STRING;
        break;
    case fundamental_type::wchar_t_:
        size = 4;
        kind = lex::LEX_TOKEN_WIDE_STRING;
        break;
    case fundamental_type::char8_t_:
        kind = lex::LEX_TOKEN_UTF8_STRING;
        break;
    default:
        break;
    }
    const uint32_t *units = tokens.files.phase7().string_code_units();
    const literal_value &v = tokens.files.value_of(t);
    owned_array<uint8_t> bytes;
    uint32_t count = v.string_length + 1;
    bytes.resize(static_cast<size_t>(count) * size);
    for (uint32_t i = 0; i < count; i++) {
        uint32_t u = 0;
        if (i < v.string_length)
            u = units[v.string_offset + i];
        /* little-endian, as the targets are */
        for (uint8_t b = 0; b < size; b++)
            bytes[static_cast<size_t>(i) * size + b] =
                static_cast<uint8_t>(u >> (8 * b));
    }
    return cc::ast_builder_string(c, type(element, n.at), bytes.data(), count,
                                  size, kind);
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

uint32_t c_lowering::source_location(const semantic_node &n)
{
    token_index at = n.at;
    entity_index function = n.entity_b();
    auto which = static_cast<source_location_builtin>(n.op);
    /* (a constant value's object stays where it was made) */
    if (call_site_at && which != source_location_builtin::placed_object) {
        at = call_site_at;
        function = call_site_function;
    }
    source_position p = tokens.position(at);
    cc::ast_qualified_type t = ast_unqualified_type(type(n.type, n.at));
    if (which == source_location_builtin::line)
        return cc::ast_builder_integer(c, t, p.line);
    if (which == source_location_builtin::column)
        return cc::ast_builder_integer(c, t, p.column);
    auto make_cstr = [&](const char *str, size_t len,
                         cc::ast_qualified_type ptr_t) {
        owned_array<uint8_t> bytes;
        bytes.resize(len + 1);
        for (size_t i = 0; i < len; i++)
            bytes[i] = static_cast<uint8_t>(str[i]);
        bytes[len] = 0;
        cc::ast_qualified_type ch = cc::ast_builder_type_qualified(
            c, cc::ast_builder_type_basic(cc::AST_TYPE_CHAR),
            cc::AST_QUALIFIER_CONST);
        uint32_t array = cc::ast_builder_string(
            c, ch, bytes.data(), static_cast<uint32_t>(bytes.size()), 1,
            lex::LEX_TOKEN_STRING);
        return cast(array, ptr_t, cc::AST_CAST_ARRAY_DECAY);
    };
    if (which == source_location_builtin::object ||
        which == source_location_builtin::placed_object) {
        qualified_type pointee = record(n.type).operand;
        cc::ast_qualified_type impl_t = type(pointee, n.at);
        for (const EmittedSourceLocation &e : source_locations)
            if (e.line == p.line && e.column == p.column &&
                e.function == function && same_file(e.file, p.file_name)) {
                uint32_t var = c_variable(c, e.symbol, impl_t);
                address_taken(var);
                return address_of(var, t);
            }
        cc::ast_qualified_type cchar_p =
            pointer_to(cc::ast_builder_type_qualified(
                c, cc::ast_builder_type_basic(cc::AST_TYPE_CHAR),
                cc::AST_QUALIFIER_CONST));
        const char *fname = "";
        if (p.file_name)
            fname = p.file_name;
        uint32_t file_expr = make_cstr(fname, strlen(fname), cchar_p);
        /* (the function's name as __PRETTY_FUNCTION__ has it) */
        owned_buffer func_text;
        if (function &&
            !analysis.predefined_name_text(function, PredefinedNameForm::pretty,
                                           func_text, n.at))
            spelling(function, func_text);
        uint32_t func_expr =
            make_cstr(func_text.data(), func_text.size(), cchar_p);
        cc::ast_qualified_type uint_t =
            cc::ast_builder_type_basic(cc::AST_TYPE_UNSIGNED_INT);
        std::array<uint32_t, 4> values = {
            file_expr,
            func_expr,
            cc::ast_builder_integer(c, uint_t, p.line),
            cc::ast_builder_integer(c, uint_t, p.column),
        };
        owned_buffer sym_name;
        common::buffer_format_append(sym_name.get(), ".L__srcloc.%u",
                                     ++generated_suffix);
        uint32_t s = cc::ast_builder_symbol(
            c, cc::AST_SYMBOL_VARIABLE, sym_name.data(), sym_name.size(),
            impl_t, cc::AST_STORAGE_STATIC, 0, 0);
        cc::ast_builder_toplevel(c, s);
        uint32_t init =
            make(cc::AST_NODE_INITIALIZER, impl_t, 0,
                 cc::ast_builder_list(c, values.data(), 4), 4, 0, 0);
        cc::ast_builder_symbol_body(c, s, init);
        cc::ast_builder_symbol_flags_add(
            c, s, cc::AST_SYMBOL_FLAG_DEFINED | cc::AST_SYMBOL_FLAG_USED);
        source_locations.append({.file = p.file_name,
                                 .line = p.line,
                                 .column = p.column,
                                 .function = function,
                                 .symbol = s});
        uint32_t var = c_variable(c, s, impl_t);
        address_taken(var);
        return address_of(var, t);
    }
    owned_buffer text;
    if (which == source_location_builtin::function) {
        if (function)
            spelling(function, text);
    } else {
        const char *name = p.file_name;
        if (which == source_location_builtin::file_name) {
            const char *slash = strrchr(name, '/');
            if (slash)
                name = slash + 1;
        }
        common::buffer_string_append(text.get(), name);
    }
    return make_cstr(text.data(), text.size(), t);
}

/* [dcl.fct.def.general]/8: the function's name as a string constant */
uint32_t c_lowering::predefined_name(const semantic_node &n)
{
    owned_buffer text;
    analysis.predefined_name_text(
        n.entity_b(), static_cast<PredefinedNameForm>(n.op), text, n.at);
    owned_array<uint8_t> bytes;
    bytes.resize(text.size() + 1);
    for (size_t i = 0; i < text.size(); i++)
        bytes[i] = static_cast<uint8_t>(text.data()[i]);
    bytes[text.size()] = 0;
    qualified_type element = record(n.type).operand;
    return cc::ast_builder_string(c, type(element, n.at), bytes.data(),
                                  static_cast<uint32_t>(bytes.size()), 1,
                                  lex::LEX_TOKEN_STRING);
}

/* [dcl.fct.default]/5: the argument's builtins are those of the call */
uint32_t c_lowering::default_argument(const semantic_node &n)
{
    token_index outer_at = call_site_at;
    entity_index outer_function = call_site_function;
    if (!outer_at) {
        call_site_at = n.at;
        call_site_function = n.entity_b();
    }
    uint32_t made = expression(n.a);
    call_site_at = outer_at;
    call_site_function = outer_function;
    return made;
}

uint32_t c_lowering::conversion(const semantic_node &n)
{
    cc::ast_qualified_type t = ast_unqualified_type(type(n.type, n.at));
    switch (static_cast<conversion_kind>(n.op)) {
    case conversion_kind::lvalue_to_rvalue:
        /* [dcl.init.list]/5: a std::initializer_list's pointer to its
           backing array (backing_array): the array's address, said so for
           code generation, which must keep the frame while it is held (no
           sibling call) */
        if (node(n.a).kind == semantic_node::Kind::compound_literal &&
            record(node(n.a).type).kind == type::Kind::array) {
            uint32_t array = object(n.a);
            address_taken(array);
            return cast(array, t, cc::AST_CAST_ARRAY_DECAY);
        }
        /* [ext:clang_atomic] an atomic object's value: C's atomic load, a
           conversion of the atomic lvalue to its value type */
        if (analysis.type_table[node(n.a).type.unqualified()].kind ==
            type::Kind::atomic) {
            /* (a constant's value, of the value type: clang folds a
               constexpr atomic's read) */
            const semantic_node &object = node(n.a);
            if (folded_read(object)) {
                semantic_node value = object;
                value.value = analysis.entity_table[object.entity_a()].value;
                value.type = n.type;
                value.evaluation = constness::constant;
                return constant(value);
            }
            return cast(read(n.a), t, cc::AST_CAST_NOP);
        }
        {
            /* [expr.const]/5.8.1: a constexpr pointer variable is usable
               in constant expressions, its read the constant its
               initializer is (clang folds it: the variable is not emitted
               for a read) */
            const semantic_node &object = node(n.a);
            if (object.kind == semantic_node::Kind::entity) {
                const entity &x = analysis.entity_table[object.entity_a()];
                if (x.kind == entity::Kind::variable && x.constexpr_ &&
                    x.definition && !x.type.cv().has(cv_volatile) &&
                    analysis.type_table[x.type.unqualified()].kind ==
                        type::Kind::pointer &&
                    analysis.type_table[node(x.definition).type.unqualified()]
                            .kind == type::Kind::pointer)
                    return expression(x.definition);
            }
        }
        return read(n.a);
    case conversion_kind::array_to_pointer: {
        uint32_t a = object(n.a);
        address_taken(a);
        return cast(a, t, cc::AST_CAST_ARRAY_DECAY);
    }
    case conversion_kind::function_to_pointer:
        return cast(expression(n.a), t, cc::AST_CAST_FUNCTION_DECAY);
    case conversion_kind::integral:
        return cast(expression(n.a), t, cc::AST_CAST_INTEGER);
    case conversion_kind::floating:
        return cast(expression(n.a), t, cc::AST_CAST_FLOAT_TO_FLOAT);
    case conversion_kind::floating_integral: {
        const struct type &to = record(n.type);
        bool to_floating = to.fundamental == fundamental_type::float_ ||
                           to.fundamental == fundamental_type::double_ ||
                           to.fundamental == fundamental_type::long_double ||
                           to.fundamental == fundamental_type::float16;
        if (to_floating)
            return cast(expression(n.a), t, cc::AST_CAST_INTEGER_TO_FLOAT);
        return cast(expression(n.a), t, cc::AST_CAST_FLOAT_TO_INTEGER);
    }
    case conversion_kind::boolean:
        if (record(node(n.a).type).kind == type::Kind::pointer_to_member)
            return member_pointer_test(n.a, n.at);
        return cast(expression(n.a), t, cc::AST_CAST_BOOL);
    case conversion_kind::null_member_pointer:
    case conversion_kind::member_pointer_to_derived:
    case conversion_kind::member_pointer_to_base:
        return member_pointer_conversion(n);
    case conversion_kind::member_pointer_qualification:
        return expression(n.a);
    case conversion_kind::null_pointer: {
        /* [conv.ptr]/1: "A null pointer constant can be converted to a
           pointer type; the result is the null pointer value of that
           type"; the constant has no effect to keep */
        uint32_t zero = cc::ast_builder_integer(
            c, cc::ast_builder_type_basic(cc::AST_TYPE_INT), 0);
        uint32_t null = cast(zero, t, cc::AST_CAST_NULL_POINTER);
        if (node(n.a).evaluation == constness::constant)
            return null;
        /* a prvalue of type std::nullptr_t that is no constant (a call's
           result) is evaluated, its value the null pointer ([conv.ptr]/1;
           clang's Sema: return invalidNRVO(), a lambda that resets the
           named return information) */
        uint32_t operand = expression(n.a);
        if (!operand)
            return 0;
        return comma(t, cast(operand, void_type, cc::AST_CAST_VOID), null);
    }
    case conversion_kind::pointer:
    case conversion_kind::qualification_cast:
    case conversion_kind::pointer_cast:
        return cast(expression(n.a), t, cc::AST_CAST_POINTER_TO_POINTER);
    case conversion_kind::dynamic_cast_reference: {
        /* [abi:dynamic_cast] on the object's address, never null;
           [expr.dynamic.cast]/9: __cxa_bad_cast where the result is */
        if (!collecting)
            return fail("a dynamic_cast to a reference outside a statement",
                        n.at);
        cc::ast_qualified_type vp = pointer_to(void_type);
        cc::ast_qualified_type ptrdiff =
            cc::ast_builder_type_basic(cc::AST_TYPE_LONG);
        uint32_t src_ti =
            typeinfo_address(analysis.type_table[node(n.a).type.unqualified()]
                                 .operand.unqualified(),
                             n.at);
        uint32_t dst_ti = typeinfo_address(
            analysis.type_table[n.type.unqualified()].operand.unqualified(),
            n.at);
        uint32_t operand = expression(n.a);
        if (!src_ti || !dst_ti || !operand)
            return 0;
        std::array<cc::ast_qualified_type, 4> params = {vp, vp, vp, ptrdiff};
        std::array<uint32_t, 4> args = {
            cast(operand, vp, cc::AST_CAST_POINTER_TO_POINTER), src_ti, dst_ti,
            cc::ast_builder_integer(c, ptrdiff, -1)};
        uint32_t call = runtime_call(cxa_dynamic_cast, "__dynamic_cast", vp,
                                     params.data(), args.data(), 4);
        cc::ast_qualified_type result = ast_unqualified_type(t);
        uint32_t found = full_expression_temporary(result);
        uint32_t set =
            assign(result, c_variable(c, found, result),
                   cast(call, result, cc::AST_CAST_POINTER_TO_POINTER));
        uint32_t bad = runtime_call(cxa_bad_cast, "__cxa_bad_cast", void_type,
                                    nullptr, nullptr, 0);
        uint32_t checked = make(
            cc::AST_NODE_CONDITIONAL, result,
            truth(c_variable(c, found, result)), c_variable(c, found, result),
            comma(result, bad, c_variable(c, found, result)), 0, 0);
        return comma(result, set, checked);
    }
    case conversion_kind::dynamic_cast_: {
        /* [abi:dynamic_cast]: void *__dynamic_cast(const void *sub,
           const __class_type_info *src, const __class_type_info *dst,
           ptrdiff_t src2dst_offset); null pointer yields null without calling
           __dynamic_cast */
        reread r;
        uint32_t first =
            read_first(n.a, r,
                       "a dynamic_cast operand with side effects outside a "
                       "statement");
        if (!first)
            return 0;
        cc::ast_qualified_type vp = pointer_to(void_type);
        cc::ast_qualified_type ptrdiff =
            cc::ast_builder_type_basic(cc::AST_TYPE_LONG);
        const struct type &pointee =
            record(analysis.type_table[n.type.unqualified()].operand);
        if (pointee.kind == type::Kind::fundamental &&
            pointee.fundamental == fundamental_type::void_) {
            /* [expr.dynamic.cast]/7: the most derived object, the offset to
               top ([abi:vtable-components]) from the object */
            uint32_t second = read_again(r);
            uint32_t moved = table_adjusted(second, read_again(r), -2, t);
            if (!moved)
                return 0;
            uint32_t null = cast(cc::ast_builder_integer(c, ptrdiff, 0), t,
                                 cc::AST_CAST_NULL_POINTER);
            return make(cc::AST_NODE_CONDITIONAL, ast_unqualified_type(t),
                        truth(first), moved, null, 0, 0);
        }
        uint32_t src_ti =
            typeinfo_address(analysis.type_table[node(n.a).type.unqualified()]
                                 .operand.unqualified(),
                             n.at);
        uint32_t dst_ti = typeinfo_address(
            analysis.type_table[n.type.unqualified()].operand.unqualified(),
            n.at);
        if (!src_ti || !dst_ti)
            return 0;
        uint32_t sub = cast(read_again(r), vp, cc::AST_CAST_POINTER_TO_POINTER);
        std::array<cc::ast_qualified_type, 4> params = {vp, vp, vp, ptrdiff};
        std::array<uint32_t, 4> args = {
            sub, src_ti, dst_ti, cc::ast_builder_integer(c, ptrdiff, -1)};
        uint32_t call = runtime_call(cxa_dynamic_cast, "__dynamic_cast", vp,
                                     params.data(), args.data(), 4);
        uint32_t null_src =
            cast(cc::ast_builder_integer(c, ptrdiff, 0),
                 type(node(n.a).type, n.at), cc::AST_CAST_INTEGER_TO_POINTER);
        uint32_t null_dst = cast(cc::ast_builder_integer(c, ptrdiff, 0), t,
                                 cc::AST_CAST_INTEGER_TO_POINTER);
        uint32_t nonnull = make(
            cc::AST_NODE_BINARY, cc::ast_builder_type_basic(cc::AST_TYPE_INT),
            first, null_src, 0, lex::LEX_TOKEN_EXCLAMATION_EQUAL, 0);
        return make(cc::AST_NODE_CONDITIONAL, ast_unqualified_type(t), nonnull,
                    cast(call, t, cc::AST_CAST_POINTER_TO_POINTER), null_dst, 0,
                    0);
    }
    case conversion_kind::derived_to_base:
        if (analysis.entity_table[n.entity_b()].virtual_base) {
            /* [class.mi]/4: a virtual base, where the object's virtual
               table says ([abi:vtable-components] vbase offset); in a
               complete object constructor or destructor, *this is a
               complete object whose layout gives the offset */
            entity_index k = analysis.entity_table[n.entity_b()].enclosing;
            entity_index v =
                record(analysis.entity_table[n.entity_b()].type).entity;
            if ((structor_variant == 1 || structor_variant == 3) &&
                k == structor_class && at_this(n.a)) {
                uint32_t p = expression(n.a);
                if (!p)
                    return 0;
                return offset_pointer(
                    p,
                    static_cast<int64_t>(
                        analysis.entity_table[n.entity_b()].details().offset),
                    t);
            }
            /* the pointer read three times: a temporary holds one with
               side effects */
            reread r;
            uint32_t first =
                read_first(n.a, r,
                           "a pointer to a virtual base of an expression with "
                           "side effects outside a statement");
            if (!first)
                return 0;
            uint32_t second = read_again(r);
            uint32_t third = read_again(r);
            if (node(n.a).kind == semantic_node::Kind::address) {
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
                         c, cc::ast_builder_type_basic(cc::AST_TYPE_INT), 0),
                     t, cc::AST_CAST_NULL_POINTER);
            return make(
                cc::AST_NODE_CONDITIONAL, ast_unqualified_type(t), truth(first),
                virtual_base_address(second, third, k, v, t), null, 0, 0);
        }
        /* [conv.ptr]/3: a base at offset 0 (which analysis makes sure
           of): the same address, a null pointer one too */
        if (analysis.entity_table[n.entity_b()].details().offset)
            return null_checked_offset(
                n,
                static_cast<int64_t>(
                    analysis.entity_table[n.entity_b()].details().offset),
                t);
        return cast(expression(n.a), t, cc::AST_CAST_POINTER_TO_POINTER);
    case conversion_kind::base_to_derived:
        /* [expr.static.cast]/11: "the resulting pointer points to the
           enclosing object of type D": the base's offset subtracted */
        if (analysis.entity_table[n.entity_b()].details().offset)
            return null_checked_offset(
                n,
                -static_cast<int64_t>(
                    analysis.entity_table[n.entity_b()].details().offset),
                t);
        return cast(expression(n.a), t, cc::AST_CAST_POINTER_TO_POINTER);
    case conversion_kind::pointer_to_integral:
        return cast(expression(n.a), t, cc::AST_CAST_POINTER_TO_INTEGER);
    case conversion_kind::bit_cast:
        /* an array operand, an lvalue: its bytes read as the type */
        if (record(node(n.a).type).kind == type::Kind::array)
            return dereference(
                cast(address_of(expression(n.a),
                                pointer_to(type(node(n.a).type, n.at))),
                     pointer_to(t), cc::AST_CAST_POINTER_TO_POINTER),
                t);
        return cast(expression(n.a), t, cc::AST_CAST_BIT_CAST);
    case conversion_kind::vector_cast: {
        int kind = cc::AST_CAST_VECTOR_BITS;
        if (is_vector_kind(record(n.type).kind))
            kind = cc::AST_CAST_UNION;
        if (is_vector_kind(record(n.type).kind) &&
            is_vector_kind(record(node(n.a).type).kind))
            kind = cc::AST_CAST_NOP;
        return cast(expression(n.a), t, kind);
    }
    case conversion_kind::vector_splat:
        return cast(expression(n.a), t, cc::AST_CAST_SPLAT);
    case conversion_kind::vector_convert:
        return cc::ast_builder_convert_vector(c, t, expression(n.a));
    case conversion_kind::integral_to_pointer:
        return cast(expression(n.a), t, cc::AST_CAST_INTEGER_TO_POINTER);
    case conversion_kind::to_void:
        return cast(discard_written(n.a), void_type, cc::AST_CAST_VOID);
    }
    return fail("a conversion", n.at);
}

} // namespace cplusplus::lowering
